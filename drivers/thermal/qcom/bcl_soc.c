// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2018, The Linux Foundation. All rights reserved.
 *
 * QTI battery state of charge thermal sensor driver, ported from the
 * downstream Xiaomi SM8150 4.14 kernel to the ACK 7.3.2 thermal framework.
 *
 * The downstream driver registered a thermal_zone_of_device_ops sensor and
 * relied on the out-of-tree "tracks-low"/low_limits_cap governor to trigger
 * when the reported state of charge dropped below the trip temperature.
 * Mainline thermal only evaluates high-temperature trips, so this port
 * reports battery depletion (100 - capacity) and uses temperature=90 in DT
 * to represent a 10% remaining-charge trip, matching the newer QTI
 * implementation.  The thermal core's set_trips() callback and battery
 * notifier work are updated to the mainline thermal_zone_device_ops API.
 */

#define pr_fmt(fmt) "%s:%s " fmt, KBUILD_MODNAME, __func__

#include <linux/module.h>
#include <linux/workqueue.h>
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/power_supply.h>
#include <linux/slab.h>
#include <linux/thermal.h>

#define BCL_DRIVER_NAME       "bcl_soc_peripheral"

struct bcl_device {
	struct device			*dev;
	struct notifier_block		psy_nb;
	struct work_struct		soc_eval_work;
	int				trip_temp;
	int				trip_val;
	struct mutex			state_trans_lock;
	bool				irq_enabled;
	bool				removing;
	struct thermal_zone_device	*tz_dev;
	struct thermal_zone_device_ops	ops;
};

static int bcl_read_soc(struct bcl_device *bcl, int *val)
{
	union power_supply_propval ret = {0,};
	struct power_supply *batt_psy;
	int err;

	/* 0 means full battery (no depletion), safe when battery is absent. */
	*val = 0;
	batt_psy = power_supply_get_by_name("battery");
	if (!batt_psy)
		return 0;

	err = power_supply_get_property(batt_psy,
					POWER_SUPPLY_PROP_CAPACITY, &ret);
	power_supply_put(batt_psy);
	if (err) {
		dev_err(bcl->dev, "battery percentage read error:%d\n", err);
		return err;
	}
	if (ret.intval < 0 || ret.intval > 100) {
		dev_err(bcl->dev, "invalid battery capacity:%d\n", ret.intval);
		return -ERANGE;
	}

	/* Convert remaining charge to depletion for mainline high trips. */
	*val = 100 - ret.intval;
	pr_debug("soc:%d depletion:%d\n", ret.intval, *val);

	return 0;
}

static int bcl_get_soc_temp(struct thermal_zone_device *tz, int *temp)
{
	struct bcl_device *bcl = thermal_zone_device_priv(tz);

	if (!bcl)
		return -EINVAL;

	return bcl_read_soc(bcl, temp);
}

static int bcl_set_soc_trips(struct thermal_zone_device *tz, int low, int high)
{
	struct bcl_device *bcl = thermal_zone_device_priv(tz);

	if (!bcl)
		return -EINVAL;

	mutex_lock(&bcl->state_trans_lock);
	if (bcl->removing || high == bcl->trip_temp) {
		mutex_unlock(&bcl->state_trans_lock);
		return 0;
	}

	dev_dbg(bcl->dev, "soc depletion threshold:%d\n", high);
	bcl->trip_temp = high;
	if (high == INT_MAX) {
		bcl->irq_enabled = false;
		mutex_unlock(&bcl->state_trans_lock);
		return 0;
	}
	bcl->irq_enabled = true;
	mutex_unlock(&bcl->state_trans_lock);

	schedule_work(&bcl->soc_eval_work);

	return 0;
}

static void bcl_evaluate_soc(struct work_struct *work)
{
	struct bcl_device *bcl = container_of(work, struct bcl_device,
					      soc_eval_work);
	int battery_depletion;

	if (!bcl->tz_dev)
		return;

	if (bcl_read_soc(bcl, &battery_depletion))
		return;

	mutex_lock(&bcl->state_trans_lock);
	if (!bcl->irq_enabled || battery_depletion < bcl->trip_temp) {
		mutex_unlock(&bcl->state_trans_lock);
		return;
	}
	bcl->trip_val = battery_depletion;
	mutex_unlock(&bcl->state_trans_lock);

	thermal_zone_device_update(bcl->tz_dev, THERMAL_TRIP_VIOLATED);
}

static int battery_supply_callback(struct notifier_block *nb,
				   unsigned long event, void *data)
{
	struct bcl_device *bcl = container_of(nb, struct bcl_device, psy_nb);
	struct power_supply *psy = data;

	if (!psy || strcmp(psy->desc->name, "battery"))
		return NOTIFY_OK;

	schedule_work(&bcl->soc_eval_work);

	return NOTIFY_OK;
}

static void bcl_soc_remove(struct platform_device *pdev)
{
	struct bcl_device *bcl = dev_get_drvdata(&pdev->dev);

	if (!bcl)
		return;

	bcl->removing = true;
	power_supply_unreg_notifier(&bcl->psy_nb);
	cancel_work_sync(&bcl->soc_eval_work);
	if (bcl->tz_dev) {
		devm_thermal_of_zone_unregister(&pdev->dev, bcl->tz_dev);
		bcl->tz_dev = NULL;
	}
}

static int bcl_soc_probe(struct platform_device *pdev)
{
	struct bcl_device *bcl;
	int ret;

	bcl = devm_kzalloc(&pdev->dev, sizeof(*bcl), GFP_KERNEL);
	if (!bcl)
		return -ENOMEM;

	bcl->dev = &pdev->dev;
	mutex_init(&bcl->state_trans_lock);
	bcl->ops.get_temp = bcl_get_soc_temp;
	bcl->ops.set_trips = bcl_set_soc_trips;
	INIT_WORK(&bcl->soc_eval_work, bcl_evaluate_soc);
	bcl->psy_nb.notifier_call = battery_supply_callback;

	ret = power_supply_reg_notifier(&bcl->psy_nb);
	if (ret) {
		dev_err(&pdev->dev,
			"soc notifier registration error. err:%d\n", ret);
		return ret;
	}

	bcl->tz_dev = devm_thermal_of_zone_register(&pdev->dev, 0, bcl,
						    &bcl->ops);
	if (IS_ERR(bcl->tz_dev)) {
		ret = PTR_ERR(bcl->tz_dev);
		bcl->tz_dev = NULL;
		power_supply_unreg_notifier(&bcl->psy_nb);
		cancel_work_sync(&bcl->soc_eval_work);
		return dev_err_probe(&pdev->dev, ret,
				     "soc TZ register failed\n");
	}

	dev_set_drvdata(&pdev->dev, bcl);
	thermal_zone_device_update(bcl->tz_dev, THERMAL_DEVICE_UP);
	schedule_work(&bcl->soc_eval_work);

	return 0;
}

static const struct of_device_id bcl_match[] = {
	{
		.compatible = "qcom,msm-bcl-soc",
	},
	{},
};
MODULE_DEVICE_TABLE(of, bcl_match);

static struct platform_driver bcl_driver = {
	.probe  = bcl_soc_probe,
	.remove = bcl_soc_remove,
	.driver = {
		.name           = BCL_DRIVER_NAME,
		.of_match_table = bcl_match,
	},
};
module_platform_driver(bcl_driver);

MODULE_DESCRIPTION("Qualcomm BCL battery state of charge thermal driver");
MODULE_LICENSE("GPL v2");
