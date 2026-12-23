// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2018-2019, The Linux Foundation. All rights reserved.
 *
 * BCL PMIC5 peripheral thermal monitor driver, ported from the downstream
 * Xiaomi SM8150 4.14 kernel to the ACK 7.3.2 thermal framework.
 *
 * The downstream driver used the out-of-tree thermal_zone_of_device_ops and
 * of_thermal_handle_trip_temp()/of_thermal_handle_trip() helpers.  This port
 * uses the upstream thermal_zone_device_ops obtained through
 * devm_thermal_of_zone_register() and notifies the thermal core with
 * thermal_zone_device_update(..., THERMAL_TRIP_VIOLATED).  Only the PMIC5
 * battery current level (lvl0/lvl1/lvl2) IRQ driven sensors are wired to
 * thermal zones in the board DTS; the VBAT/IBAT sensors are still registered
 * when matching thermal-zones exist, but are left unused on nabu because the
 * mainline thermal core has no "tracks-low"/low_limits_cap trips.
 */

#define pr_fmt(fmt) "%s:%s " fmt, KBUILD_MODNAME, __func__

#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/regmap.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/bitops.h>
#include <linux/math64.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/property.h>
#include <linux/thermal.h>

#define BCL_DRIVER_NAME       "bcl_pmic5"
#define BCL_MONITOR_EN        0x46
#define BCL_IRQ_STATUS        0x08

#define BCL_IBAT_HIGH         0x4B
#define BCL_IBAT_TOO_HIGH     0x4C
#define BCL_IBAT_READ         0x86
#define BCL_IBAT_SCALING_UA   78127

#define BCL_VBAT_READ         0x76

#define BCL_IRQ_L0       0x1
#define BCL_IRQ_L1       0x2
#define BCL_IRQ_L2       0x4

#define BCL_VBAT_SCALING_UV   49827
#define BCL_VBAT_NO_READING   127

#define MAX_PERPH_COUNT       2

enum bcl_dev_type {
	BCL_IBAT_LVL0,
	BCL_IBAT_LVL1,
	BCL_VBAT_LVL0,
	BCL_VBAT_LVL1,
	BCL_VBAT_LVL2,
	BCL_LVL0,
	BCL_LVL1,
	BCL_LVL2,
	BCL_TYPE_MAX,
};

static const char * const bcl_int_names[BCL_TYPE_MAX] = {
	"bcl-ibat-lvl0",
	"bcl-ibat-lvl1",
	"bcl-vbat-lvl0",
	"bcl-vbat-lvl1",
	"bcl-vbat-lvl2",
	"bcl-lvl0",
	"bcl-lvl1",
	"bcl-lvl2",
};

struct bcl_device;

struct bcl_peripheral_data {
	int                     irq_num;
	int                     status_bit_idx;
	int                     trip_thresh;
	int                     last_val;
	struct mutex            state_trans_lock;
	bool                    irq_enabled;
	enum bcl_dev_type       type;
	struct thermal_zone_device_ops ops;
	struct thermal_zone_device *tz_dev;
	struct bcl_device       *dev;
};

struct bcl_device {
	struct regmap           *regmap;
	uint16_t                fg_bcl_addr;
	struct bcl_peripheral_data param[BCL_TYPE_MAX];
};

static int bcl_device_ct;
static bool ibat_use_qg_adc;

static int bcl_read_register(struct bcl_device *bcl_perph, int16_t reg_offset,
			     unsigned int *data)
{
	int ret;

	if (!bcl_perph) {
		pr_err("BCL device not initialized\n");
		return -EINVAL;
	}

	ret = regmap_read(bcl_perph->regmap,
			  (bcl_perph->fg_bcl_addr + reg_offset), data);
	if (ret < 0)
		pr_err("Error reading register 0x%04x err:%d\n",
		       bcl_perph->fg_bcl_addr + reg_offset, ret);
	else
		pr_debug("Read register:0x%04x value:0x%02x\n",
			 bcl_perph->fg_bcl_addr + reg_offset, *data);

	return ret;
}

static int bcl_write_register(struct bcl_device *bcl_perph,
			      int16_t reg_offset, uint8_t data)
{
	uint16_t base;
	int ret;

	if (!bcl_perph) {
		pr_err("BCL device not initialized\n");
		return -EINVAL;
	}

	base = bcl_perph->fg_bcl_addr;
	ret = regmap_write(bcl_perph->regmap, base + reg_offset, data);
	if (ret < 0) {
		pr_err("Error writing register:0x%04x val:0x%02x err:%d\n",
		       base + reg_offset, data, ret);
		return ret;
	}
	pr_debug("wrote 0x%02x to 0x%04x\n", data, base + reg_offset);

	return 0;
}

static void convert_adc_to_vbat_val(int *val)
{
	*val = (*val * BCL_VBAT_SCALING_UV) / 1000;
}

static void convert_ibat_to_adc_val(int *val)
{
	/*
	 * Threshold register is bit shifted from ADC MSB.
	 * So the scaling factor is half.
	 */
	if (ibat_use_qg_adc)
		*val = (int)div_s64(*val * 2000 * 2, BCL_IBAT_SCALING_UA);
	else
		*val = (int)div_s64(*val * 2000, BCL_IBAT_SCALING_UA);
}

static void convert_adc_to_ibat_val(int *val)
{
	/* Scaling factor will be half if ibat_use_qg_adc is true */
	if (ibat_use_qg_adc)
		*val = (int)div_s64(*val * BCL_IBAT_SCALING_UA, 2 * 1000);
	else
		*val = (int)div_s64(*val * BCL_IBAT_SCALING_UA, 1000);
}

static int bcl_set_ibat(struct thermal_zone_device *tz, int low, int high)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);
	int ret = 0, ibat_ua, thresh_value;
	int8_t val = 0;
	int16_t addr;

	if (!bat_data)
		return -EINVAL;

	mutex_lock(&bat_data->state_trans_lock);
	thresh_value = high;
	if (bat_data->trip_thresh == thresh_value)
		goto set_trip_exit;

	if (bat_data->irq_num && bat_data->irq_enabled) {
		disable_irq_nosync(bat_data->irq_num);
		bat_data->irq_enabled = false;
	}
	if (thresh_value == INT_MAX) {
		bat_data->trip_thresh = thresh_value;
		goto set_trip_exit;
	}

	ibat_ua = thresh_value;
	convert_ibat_to_adc_val(&thresh_value);
	val = (int8_t)thresh_value;
	switch (bat_data->type) {
	case BCL_IBAT_LVL0:
		addr = BCL_IBAT_HIGH;
		pr_debug("ibat high threshold:%d mA ADC:0x%02x\n",
			 ibat_ua, val);
		break;
	case BCL_IBAT_LVL1:
		addr = BCL_IBAT_TOO_HIGH;
		pr_debug("ibat too high threshold:%d mA ADC:0x%02x\n",
			 ibat_ua, val);
		break;
	default:
		goto set_trip_exit;
	}
	ret = bcl_write_register(bat_data->dev, addr, val);
	if (ret)
		goto set_trip_exit;
	bat_data->trip_thresh = ibat_ua;

	if (bat_data->irq_num && !bat_data->irq_enabled) {
		enable_irq(bat_data->irq_num);
		bat_data->irq_enabled = true;
	}

set_trip_exit:
	mutex_unlock(&bat_data->state_trans_lock);

	return ret;
}

static int bcl_read_ibat(struct thermal_zone_device *tz, int *adc_value)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);
	unsigned int val = 0;
	int ret;

	if (!bat_data)
		return -EINVAL;

	ret = bcl_read_register(bat_data->dev, BCL_IBAT_READ, &val);
	if (ret)
		return ret;

	/* IBat ADC reading is in 2's compliment form */
	*adc_value = sign_extend32(val, 7);
	if (val == 0) {
		/*
		 * The sensor sometime can read a value 0 if there is
		 * consecutive reads.
		 */
		*adc_value = bat_data->last_val;
	} else {
		convert_adc_to_ibat_val(adc_value);
		bat_data->last_val = *adc_value;
	}
	pr_debug("ibat:%d mA ADC:0x%02x\n", bat_data->last_val, val);

	return 0;
}

static int bcl_set_vbat(struct thermal_zone_device *tz, int low, int high)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);

	if (!bat_data)
		return -EINVAL;

	/*
	 * Vbat thresholds are pre-configured in the PMIC and cannot be
	 * programmed.  The mainline thermal core has no tracks-low trip
	 * support, so this only keeps the legacy IRQ gating logic.
	 */
	mutex_lock(&bat_data->state_trans_lock);

	if (low == -INT_MAX && high == INT_MAX &&
	    bat_data->irq_num && bat_data->irq_enabled) {
		disable_irq_nosync(bat_data->irq_num);
		bat_data->irq_enabled = false;
		pr_debug("vbat: disable irq:%d\n", bat_data->irq_num);
	} else if ((low != -INT_MAX || high != INT_MAX) &&
		   bat_data->irq_num && !bat_data->irq_enabled) {
		enable_irq(bat_data->irq_num);
		bat_data->irq_enabled = true;
		pr_debug("vbat: enable irq:%d\n", bat_data->irq_num);
	}

	mutex_unlock(&bat_data->state_trans_lock);

	return 0;
}

static int bcl_read_vbat(struct thermal_zone_device *tz, int *adc_value)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);
	unsigned int val = 0;
	int ret;

	if (!bat_data)
		return -EINVAL;

	ret = bcl_read_register(bat_data->dev, BCL_VBAT_READ, &val);
	if (ret)
		return ret;

	*adc_value = val;
	if (*adc_value == BCL_VBAT_NO_READING) {
		*adc_value = bat_data->last_val;
	} else {
		convert_adc_to_vbat_val(adc_value);
		bat_data->last_val = *adc_value;
	}
	pr_debug("vbat:%d mV\n", bat_data->last_val);

	return 0;
}

static int bcl_set_lbat(struct thermal_zone_device *tz, int low, int high)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);

	if (!bat_data)
		return -EINVAL;

	mutex_lock(&bat_data->state_trans_lock);

	if (high == INT_MAX &&
	    bat_data->irq_num && bat_data->irq_enabled) {
		disable_irq_nosync(bat_data->irq_num);
		bat_data->irq_enabled = false;
		pr_debug("lbat[%d]: disable irq:%d\n",
			 bat_data->type, bat_data->irq_num);
	} else if (high != INT_MAX &&
		   bat_data->irq_num && !bat_data->irq_enabled) {
		enable_irq(bat_data->irq_num);
		bat_data->irq_enabled = true;
		pr_debug("lbat[%d]: enable irq:%d\n",
			 bat_data->type, bat_data->irq_num);
	}

	mutex_unlock(&bat_data->state_trans_lock);

	return 0;
}

static int bcl_read_lbat(struct thermal_zone_device *tz, int *adc_value)
{
	struct bcl_peripheral_data *bat_data = thermal_zone_device_priv(tz);
	struct bcl_device *bcl_perph;
	unsigned int val = 0;
	int ret;

	if (!bat_data)
		return -EINVAL;

	bcl_perph = bat_data->dev;
	ret = bcl_read_register(bcl_perph, BCL_IRQ_STATUS, &val);
	if (ret)
		return ret;

	switch (bat_data->type) {
	case BCL_LVL0:
		*adc_value = val & BCL_IRQ_L0;
		break;
	case BCL_LVL1:
		*adc_value = val & BCL_IRQ_L1;
		break;
	case BCL_LVL2:
		*adc_value = val & BCL_IRQ_L2;
		break;
	default:
		pr_err("Invalid sensor type:%d\n", bat_data->type);
		return -ENODEV;
	}
	bat_data->last_val = *adc_value;
	pr_debug("lbat:%d val:%d\n", bat_data->type, bat_data->last_val);

	return 0;
}

static irqreturn_t bcl_handle_irq(int irq, void *data)
{
	struct bcl_peripheral_data *perph_data = data;
	struct bcl_device *bcl_perph;
	unsigned int irq_status = 0;

	if (!perph_data->tz_dev)
		return IRQ_HANDLED;

	bcl_perph = perph_data->dev;
	bcl_read_register(bcl_perph, BCL_IRQ_STATUS, &irq_status);

	if (irq_status & perph_data->status_bit_idx) {
		pr_debug("Irq:%d triggered for bcl type:%s. status:%u\n",
			 irq, bcl_int_names[perph_data->type], irq_status);
		thermal_zone_device_update(perph_data->tz_dev,
					   THERMAL_TRIP_VIOLATED);
	}

	return IRQ_HANDLED;
}

static int bcl_get_devicetree_data(struct platform_device *pdev,
				   struct bcl_device *bcl_perph)
{
	struct device_node *dev_node = pdev->dev.of_node;
	u32 addr;
	int ret;

	ret = device_property_read_u32(&pdev->dev, "reg", &addr);
	if (ret) {
		dev_err(&pdev->dev, "No fg_bcl register base found: %d\n", ret);
		return ret;
	}
	if (addr > U16_MAX) {
		dev_err(&pdev->dev, "Invalid fg_bcl register base: 0x%x\n", addr);
		return -EINVAL;
	}
	bcl_perph->fg_bcl_addr = addr;
	pr_debug("fg_bcl@%04x\n", bcl_perph->fg_bcl_addr);

	ibat_use_qg_adc = of_property_read_bool(dev_node,
						"qcom,ibat-use-qg-adc-5a");

	return 0;
}

static void bcl_fetch_trip(struct platform_device *pdev, enum bcl_dev_type type,
			   struct bcl_peripheral_data *data,
			   irqreturn_t (*handle)(int, void *))
{
	const char *int_name = bcl_int_names[type];
	int ret, irq_num;

	mutex_lock(&data->state_trans_lock);
	data->irq_num = 0;
	data->irq_enabled = false;
	irq_num = platform_get_irq_byname(pdev, int_name);
	if (irq_num > 0 && handle) {
		ret = devm_request_threaded_irq(&pdev->dev, irq_num, NULL,
						handle,
						IRQF_TRIGGER_RISING |
						IRQF_ONESHOT,
						int_name, data);
		if (ret) {
			dev_err(&pdev->dev,
				"Error requesting trip irq. err:%d\n", ret);
			mutex_unlock(&data->state_trans_lock);
			return;
		}
		disable_irq_nosync(irq_num);
		data->irq_num = irq_num;
	} else if (irq_num > 0 && !handle) {
		disable_irq_nosync(irq_num);
		data->irq_num = irq_num;
	}
	mutex_unlock(&data->state_trans_lock);
}

static struct thermal_zone_device *
bcl_register_thermal_zone(struct platform_device *pdev, int sensor_id,
			  struct bcl_peripheral_data *data)
{
	struct thermal_zone_device *tz;
	long err;

	tz = devm_thermal_of_zone_register(&pdev->dev, sensor_id, data,
					    &data->ops);
	if (IS_ERR(tz)) {
		err = PTR_ERR(tz);
		if (err == -ENODEV)
			dev_dbg(&pdev->dev,
				"no thermal zone for %s, skipping\n",
				bcl_int_names[data->type]);
		else
			dev_err(&pdev->dev,
				"failed to register %s thermal zone: %ld\n",
				bcl_int_names[data->type], err);
		return NULL;
	}

	return tz;
}

static void bcl_vbat_init(struct platform_device *pdev,
			  enum bcl_dev_type type,
			  struct bcl_device *bcl_perph)
{
	struct bcl_peripheral_data *vbat = &bcl_perph->param[type];

	mutex_init(&vbat->state_trans_lock);
	vbat->type = type;
	vbat->dev = bcl_perph;
	vbat->ops.get_temp = bcl_read_vbat;
	vbat->ops.set_trips = bcl_set_vbat;
	vbat->irq_num = 0;
	vbat->irq_enabled = false;
	vbat->tz_dev = bcl_register_thermal_zone(pdev, type, vbat);
	if (!vbat->tz_dev)
		return;
	thermal_zone_device_update(vbat->tz_dev, THERMAL_DEVICE_UP);
}

static void bcl_probe_vbat(struct platform_device *pdev,
			   struct bcl_device *bcl_perph)
{
	bcl_vbat_init(pdev, BCL_VBAT_LVL0, bcl_perph);
	bcl_vbat_init(pdev, BCL_VBAT_LVL1, bcl_perph);
	bcl_vbat_init(pdev, BCL_VBAT_LVL2, bcl_perph);
}

static void bcl_ibat_init(struct platform_device *pdev,
			  enum bcl_dev_type type,
			  struct bcl_device *bcl_perph)
{
	struct bcl_peripheral_data *ibat = &bcl_perph->param[type];

	mutex_init(&ibat->state_trans_lock);
	ibat->type = type;
	ibat->dev = bcl_perph;
	ibat->irq_num = 0;
	ibat->irq_enabled = false;
	ibat->ops.get_temp = bcl_read_ibat;
	ibat->ops.set_trips = bcl_set_ibat;
	ibat->tz_dev = bcl_register_thermal_zone(pdev, type, ibat);
	if (!ibat->tz_dev)
		return;
	thermal_zone_device_update(ibat->tz_dev, THERMAL_DEVICE_UP);
}

static void bcl_probe_ibat(struct platform_device *pdev,
			   struct bcl_device *bcl_perph)
{
	bcl_ibat_init(pdev, BCL_IBAT_LVL0, bcl_perph);
	bcl_ibat_init(pdev, BCL_IBAT_LVL1, bcl_perph);
}

static void bcl_lvl_init(struct platform_device *pdev,
			 enum bcl_dev_type type, int sts_bit_idx,
			 struct bcl_device *bcl_perph)
{
	struct bcl_peripheral_data *lbat = &bcl_perph->param[type];

	mutex_init(&lbat->state_trans_lock);
	lbat->type = type;
	lbat->dev = bcl_perph;
	lbat->status_bit_idx = sts_bit_idx;
	bcl_fetch_trip(pdev, type, lbat, bcl_handle_irq);
	if (lbat->irq_num <= 0) {
		dev_dbg(&pdev->dev, "no irq for %s, skipping\n",
			bcl_int_names[type]);
		return;
	}

	lbat->ops.get_temp = bcl_read_lbat;
	lbat->ops.set_trips = bcl_set_lbat;

	lbat->tz_dev = bcl_register_thermal_zone(pdev, type, lbat);
	if (!lbat->tz_dev)
		return;
	thermal_zone_device_update(lbat->tz_dev, THERMAL_DEVICE_UP);
}

static void bcl_probe_lvls(struct platform_device *pdev,
			   struct bcl_device *bcl_perph)
{
	bcl_lvl_init(pdev, BCL_LVL0, BCL_IRQ_L0, bcl_perph);
	bcl_lvl_init(pdev, BCL_LVL1, BCL_IRQ_L1, bcl_perph);
	bcl_lvl_init(pdev, BCL_LVL2, BCL_IRQ_L2, bcl_perph);
}

static int bcl_configure_bcl_peripheral(struct bcl_device *bcl_perph)
{
	return bcl_write_register(bcl_perph, BCL_MONITOR_EN, BIT(7));
}

static int bcl_probe(struct platform_device *pdev)
{
	struct bcl_device *bcl_perph;
	int ret;

	if (bcl_device_ct >= MAX_PERPH_COUNT) {
		dev_err(&pdev->dev, "Max bcl peripheral supported already.\n");
		return -EINVAL;
	}

	bcl_perph = devm_kzalloc(&pdev->dev, sizeof(*bcl_perph), GFP_KERNEL);
	if (!bcl_perph)
		return -ENOMEM;

	bcl_perph->regmap = dev_get_regmap(pdev->dev.parent, NULL);
	if (!bcl_perph->regmap)
		return dev_err_probe(&pdev->dev, -ENODEV,
				     "Couldn't get parent's regmap\n");

	ret = bcl_get_devicetree_data(pdev, bcl_perph);
	if (ret)
		return ret;

	bcl_probe_vbat(pdev, bcl_perph);
	bcl_probe_ibat(pdev, bcl_perph);
	bcl_probe_lvls(pdev, bcl_perph);

	ret = bcl_configure_bcl_peripheral(bcl_perph);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "Failed to enable BCL monitoring\n");

	dev_set_drvdata(&pdev->dev, bcl_perph);
	bcl_device_ct++;

	return 0;
}

static const struct of_device_id bcl_match[] = {
	{
		.compatible = "qcom,bcl-v5",
	},
	{},
};
MODULE_DEVICE_TABLE(of, bcl_match);

static struct platform_driver bcl_driver = {
	.probe  = bcl_probe,
	.driver = {
		.name           = BCL_DRIVER_NAME,
		.of_match_table = bcl_match,
	},
};
module_platform_driver(bcl_driver);

MODULE_DESCRIPTION("Qualcomm PMIC5 BCL thermal monitor driver");
MODULE_LICENSE("GPL v2");
