#include <linux/delay.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pm.h>
#include <linux/pm_runtime.h>
#include <linux/pm_wakeup.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/workqueue.h>
#include <linux/notifier.h>
#include "xiaomi_keyboard.h"
#include <drm/drm_notifier.h>

static struct xiaomi_keyboard_data *mdata;

static bool xiaomi_kb_gpio_valid(const struct gpio_desc *desc)
{
	return !IS_ERR_OR_NULL(desc);
}

static void xiaomi_keyboard_reset(void)
{
	struct gpio_desc *rst_desc;

	if (!mdata || !mdata->pdata) {
		MI_KB_ERR("reset failed!Invalid Memory\n");
		return;
	}

	rst_desc = mdata->pdata->rst_gpio;
	if (!xiaomi_kb_gpio_valid(rst_desc)) {
		MI_KB_ERR("failed to get rst gpio desc\n");
		return;
	}

	MI_KB_INFO("xiaomi keyboard IC Reset\n");
	gpiod_direction_output(rst_desc, 0);
	msleep(2);
	gpiod_direction_output(rst_desc, 1);
}

static ssize_t xiaomi_keyboard_enabled_show(struct device *dev,
					    struct device_attribute *attr,
					    char *buf)
{
	if (!mdata)
		return -EINVAL;

	return scnprintf(buf, PAGE_SIZE, "%d", mdata->user_enabled);
}

static ssize_t xiaomi_keyboard_enabled_store(struct device *dev,
					     struct device_attribute *attr,
					     const char *buf, size_t count)
{
	int value;

	if (!mdata || kstrtoint(buf, 10, &value))
		return -EINVAL;

	if (value != 0 && value != 1) {
		mutex_lock(&mdata->lock);
		xiaomi_keyboard_reset();
		mutex_unlock(&mdata->lock);
		return count;
	}

	mutex_lock(&mdata->lock);
	mdata->user_enabled = value;
	mutex_unlock(&mdata->lock);

	schedule_work(&mdata->state_work);

	return count;
}

DEVICE_ATTR(xiaomi_keyboard_enabled, (S_IRUGO | S_IWUSR | S_IWGRP),
	    xiaomi_keyboard_enabled_show, xiaomi_keyboard_enabled_store);

static struct attribute *sysfs_attrs[] = {
	&dev_attr_xiaomi_keyboard_enabled.attr,
	NULL,
};

static const struct attribute_group xiaomi_attribute_group = {
	.attrs = sysfs_attrs,
};

static irqreturn_t xiaomi_keyboard_irq_func(int irq, void *data)
{
	pm_wakeup_event(&mdata->pdev->dev, 500);
	return IRQ_HANDLED;
}

static int xiaomi_keyboard_gpio_config(struct xiaomi_keyboard_platdata *pdata,
					struct device *dev)
{
	int ret;

	if (!pdata || !xiaomi_kb_gpio_valid(pdata->rst_gpio) ||
	    !xiaomi_kb_gpio_valid(pdata->in_irq_gpio)) {
		MI_KB_ERR("required gpio descriptors invalid\n");
		return -EINVAL;
	}

	ret = gpiod_direction_output(pdata->rst_gpio, 0);
	if (ret) {
		MI_KB_ERR("Failed to set rst gpio direction\n");
		return ret;
	}

	ret = gpiod_direction_input(pdata->in_irq_gpio);
	if (ret) {
		MI_KB_ERR("Failed to set irq gpio direction\n");
		return ret;
	}

	return 0;
}

static int xiaomi_keyboard_setup_gpio(struct xiaomi_keyboard_platdata *pdata)
{
	int ret;

	if (!pdata) {
		MI_KB_ERR("xiaomi keyboard platdata is NULL\n");
		return -EINVAL;
	}

	ret = gpiod_direction_output(pdata->rst_gpio, 1);
	if (ret) {
		MI_KB_ERR("Failed to set rst gpio direction\n");
		return ret;
	}

	mdata->irq = gpiod_to_irq(pdata->in_irq_gpio);
	if (mdata->irq > 0) {
		ret = request_threaded_irq(mdata->irq, NULL,
					   xiaomi_keyboard_irq_func,
					   IRQF_TRIGGER_RISING | IRQF_ONESHOT,
					   "MiKB-IRQ", mdata);
		if (ret != 0) {
			MI_KB_ERR("request threaded irq failed\n");
			mdata->irq = 0;
			return ret;
		}
	} else {
		MI_KB_ERR("failed to get irq for in-irq gpio: %d\n",
			  mdata->irq);
		mdata->irq = 0;
	}

	return 0;
}

static int xiaomi_keyboard_resetup_gpio(struct xiaomi_keyboard_platdata *pdata)
{
	int ret;

	if (!mdata || !pdata) {
		MI_KB_ERR("mdata or pdata not ready, return!");
		return -EINVAL;
	}

	ret = gpiod_direction_output(pdata->rst_gpio, 0);
	if (ret) {
		MI_KB_ERR("Failed to set rst_gpio to output low\n");
		return ret;
	}

	if (mdata->irq > 0) {
		free_irq(mdata->irq, mdata);
		mdata->irq = 0;
	}

	return ret;
}

#ifdef CONFIG_OF
static int xiaomi_keyboard_parse_dt(struct device *dev)
{
	struct xiaomi_keyboard_platdata *pdata;
	struct gpio_desc *desc;

	pdata = mdata->pdata;

	desc = devm_gpiod_get_optional(dev, "xiaomi-keyboard,rst",
				       GPIOD_OUT_LOW);
	if (IS_ERR(desc)) {
		MI_KB_ERR("failed to get rst gpio\n");
		return PTR_ERR(desc);
	}
	if (!desc) {
		MI_KB_ERR("missing xiaomi-keyboard,rst-gpio\n");
		return -EINVAL;
	}
	pdata->rst_gpio = desc;
	MI_KB_INFO("xiaomi-kb,reset-gpio=%d\n", desc_to_gpio(desc));

	desc = devm_gpiod_get_optional(dev, "xiaomi-keyboard,in-irq",
				       GPIOD_IN);
	if (IS_ERR(desc)) {
		MI_KB_ERR("failed to get in-irq gpio\n");
		return PTR_ERR(desc);
	}
	if (!desc) {
		MI_KB_ERR("missing xiaomi-keyboard,in-irq-gpio\n");
		return -EINVAL;
	}
	pdata->in_irq_gpio = desc;
	MI_KB_INFO("xiaomi-kb,in-irq-gpio=%d\n", desc_to_gpio(desc));

	desc = devm_gpiod_get_optional(dev, "xiaomi-keyboard,vdd",
				       GPIOD_OUT_LOW);
	if (IS_ERR(desc)) {
		MI_KB_ERR("failed to get vdd gpio\n");
		return PTR_ERR(desc);
	}
	if (!desc) {
		MI_KB_ERR("missing xiaomi-keyboard,vdd-gpio\n");
		return -EINVAL;
	}
	pdata->vdd_gpio = desc;
	MI_KB_INFO("xiaomi-kb,vdd-gpio=%d\n", desc_to_gpio(desc));

	return 0;
}
#else
static int xiaomi_keyboard_parse_dt(struct device *dev)
{
	MI_KB_ERR("Xiaomi Keyboard dev is not defined\n");
	return -EINVAL;
}
#endif

/*
 * Pinctrl is optional. On ACK the shared keyboard pinctrl group is owned by
 * usb_2_hsphy (default/sleep); the keyboard node does not consume it again.
 * If a future DT moves the pinmux ownership to this node, use it when present.
 */
static int xiaomi_keyboard_pinctrl_init(struct device *dev)
{
	struct pinctrl *p;
	struct pinctrl_state *active, *suspend;

	p = devm_pinctrl_get(dev);
	if (IS_ERR_OR_NULL(p)) {
		MI_KB_INFO("no pinctrl (optional), err=%ld\n",
			   IS_ERR(p) ? (long)PTR_ERR(p) : 0L);
		return 0;
	}

	active = pinctrl_lookup_state(p, "pm_kb_active");
	if (IS_ERR_OR_NULL(active)) {
		MI_KB_INFO("state [pm_kb_active] not found, ignoring pinctrl\n");
		devm_pinctrl_put(p);
		return 0;
	}

	suspend = pinctrl_lookup_state(p, "pm_kb_suspend");
	if (IS_ERR_OR_NULL(suspend)) {
		MI_KB_INFO("state [pm_kb_suspend] not found, ignoring pinctrl\n");
		devm_pinctrl_put(p);
		return 0;
	}

	mdata->pinctrl = p;
	mdata->pins_active = active;
	mdata->pins_suspend = suspend;

	return 0;
}

static int xiaomi_keyboard_power_on(void)
{
	struct gpio_desc *vdd_desc;
	int ret;

	vdd_desc = mdata->pdata->vdd_gpio;
	MI_KB_INFO("Power On\n");

	if (!xiaomi_kb_gpio_valid(vdd_desc)) {
		MI_KB_ERR("failed to get vdd gpio desc\n");
		return -EINVAL;
	}

	ret = gpiod_direction_output(vdd_desc, 1);
	if (ret) {
		MI_KB_ERR("Failed to set vdd gpio direction\n");
		return ret;
	}

	return 0;
}

static void xiaomi_keyboard_power_off(void)
{
	struct gpio_desc *vdd_desc;

	vdd_desc = mdata->pdata->vdd_gpio;
	MI_KB_INFO("Power Off\n");

	if (!xiaomi_kb_gpio_valid(vdd_desc)) {
		MI_KB_ERR("failed to get vdd gpio desc\n");
		return;
	}

	gpiod_direction_output(vdd_desc, 0);
}

static int xiaomi_keyboard_pm_suspend(struct device *dev)
{
	mutex_lock(&mdata->lock);
	if (mdata->powered_on && mdata->irq > 0 &&
	    !mdata->irq_wake_enabled) {
		if (enable_irq_wake(mdata->irq)) {
			MI_KB_ERR("enable irq wake failed\n");
		} else {
			mdata->irq_wake_enabled = true;
		}
	}
	mutex_unlock(&mdata->lock);
	return 0;
}

static int xiaomi_keyboard_pm_resume(struct device *dev)
{
	mutex_lock(&mdata->lock);
	if (mdata->irq_wake_enabled) {
		disable_irq_wake(mdata->irq);
		mdata->irq_wake_enabled = false;
	}
	mutex_unlock(&mdata->lock);
	return 0;
}

static const struct dev_pm_ops xiaomi_keyboard_pm_ops = {
	.suspend = xiaomi_keyboard_pm_suspend,
	.resume = xiaomi_keyboard_pm_resume,
};

/* Called with mdata->lock held */
static void keyboard_pinctrl_apply_locked(bool active)
{
	struct pinctrl_state *state;
	int ret;

	if (!mdata->pinctrl)
		return;

	state = active ? mdata->pins_active : mdata->pins_suspend;
	ret = pinctrl_select_state(mdata->pinctrl, state);
	if (ret < 0) {
		MI_KB_ERR("Set %s pin state error: %d\n",
			  active ? "active" : "suspend", ret);
		return;
	}
	mdata->is_in_suspend = !active;
}

/*
 * Bring the hardware to the state described by user_enabled,
 * lid_is_closed and screen_is_on. Called with mdata->lock held.
 */
static void keyboard_apply_state_locked(void)
{
	bool on = mdata->user_enabled && !mdata->lid_is_closed;
	int ret;

	if (on && !mdata->powered_on) {
		ret = xiaomi_keyboard_power_on();
		if (ret) {
			MI_KB_ERR("Init 3.3V power failed\n");
			return;
		}
		msleep(1);
		ret = xiaomi_keyboard_setup_gpio(mdata->pdata);
		if (ret) {
			MI_KB_ERR("setup gpio failed\n");
			xiaomi_keyboard_power_off();
			return;
		}
		msleep(2);

		keyboard_pinctrl_apply_locked(mdata->screen_is_on);
		mdata->powered_on = true;
		xiaomi_keyboard_connection_change(true);
	} else if (!on && mdata->powered_on) {
		xiaomi_keyboard_connection_change(false);
		keyboard_pinctrl_apply_locked(false);
		ret = xiaomi_keyboard_resetup_gpio(mdata->pdata);
		if (ret < 0)
			MI_KB_ERR("resetup gpio failed\n");
		xiaomi_keyboard_power_off();
		mdata->powered_on = false;
	} else if (on && mdata->is_in_suspend == mdata->screen_is_on) {
		/*
		 * Do not toggle pinctrl to suspend on screen blank. Pulling down
		 * gpio4 resets/disconnects the USB link, which races with system
		 * suspend (dwc3 port HS-PHY not in L2) and immediately aborts s2idle.
		 * The keyboard remains safely powered and USB handles autosuspend.
		 */
		MI_KB_INFO("screen blank/unblank (screen_is_on=%d), keeping active pinctrl\n",
			   mdata->screen_is_on);
	} else {
		MI_KB_INFO("keyboard status do not need change!");
	}
}

static void keyboard_state_work(struct work_struct *work)
{
	struct xiaomi_keyboard_data *data =
		container_of(work, struct xiaomi_keyboard_data, state_work);

	mutex_lock(&data->lock);
	data->lid_is_closed = READ_ONCE(data->lid_sw_closed);
	keyboard_apply_state_locked();
	mutex_unlock(&data->lock);
}

static int keyboard_drm_notifier_callback(struct notifier_block *self,
					  unsigned long event, void *data)
{
	struct xiaomi_keyboard_data *kbdata =
		container_of(self, struct xiaomi_keyboard_data, drm_notif);
	enum drm_notifier_data blank;
	bool screen_is_on;
	bool changed = false;

	if (!data)
		return NOTIFY_OK;

	blank = *(const enum drm_notifier_data *)data;

	if (event == MI_DRM_EARLY_EVENT_BLANK) {
		if (blank == MI_DRM_BLANK_POWERDOWN) {
			screen_is_on = false;
			changed = true;
		}
	} else if (event == MI_DRM_EVENT_BLANK) {
		if (blank == MI_DRM_BLANK_UNBLANK) {
			screen_is_on = true;
			changed = true;
		}
	}

	if (!changed)
		return NOTIFY_OK;

	mutex_lock(&kbdata->lock);
	kbdata->screen_is_on = screen_is_on;
	mutex_unlock(&kbdata->lock);

	schedule_work(&kbdata->state_work);

	return NOTIFY_OK;
}

/*
 * Lid state via the input SW_LID switch exposed by gpio-keys.
 * ACK's gpio_keys.c has no gpio_keys_lid_notifier_* API, so listen to the
 * standard input switch event instead of modifying gpio_keys core.
 */
static bool xiaomi_kb_lid_match(struct input_handler *handler,
				struct input_dev *dev)
{
	return test_bit(EV_SW, dev->evbit) && test_bit(SW_LID, dev->swbit);
}

static int xiaomi_kb_lid_connect(struct input_handler *handler,
				 struct input_dev *dev,
				 const struct input_device_id *id)
{
	struct xiaomi_keyboard_data *kb = handler->private;
	struct input_handle *handle;
	int error;

	if (!kb)
		return -ENODEV;

	handle = kzalloc(sizeof(*handle), GFP_KERNEL);
	if (!handle)
		return -ENOMEM;

	handle->private = kb;
	handle->dev = dev;
	handle->handler = handler;
	handle->name = "xiaomi-kb-lid";

	error = input_register_handle(handle);
	if (error)
		goto err_free;

	error = input_open_device(handle);
	if (error)
		goto err_unregister;

	WRITE_ONCE(kb->lid_sw_closed, test_bit(SW_LID, dev->sw));
	schedule_work(&kb->state_work);
	MI_KB_INFO("lid handler connected to %s\n", dev->name);

	return 0;

err_unregister:
	input_unregister_handle(handle);
err_free:
	kfree(handle);
	return error;
}

static void xiaomi_kb_lid_disconnect(struct input_handle *handle)
{
	input_close_device(handle);
	input_unregister_handle(handle);
	kfree(handle);
}

static void xiaomi_kb_lid_event(struct input_handle *handle,
				unsigned int type, unsigned int code, int value)
{
	struct xiaomi_keyboard_data *kb = handle->private;
	bool closed;

	if (type != EV_SW || code != SW_LID)
		return;

	closed = !!value;
	if (closed == READ_ONCE(kb->lid_sw_closed))
		return;

	WRITE_ONCE(kb->lid_sw_closed, closed);
	schedule_work(&kb->state_work);
}

static const struct input_device_id xiaomi_kb_lid_ids[] = {
	{
		.flags = INPUT_DEVICE_ID_MATCH_EVBIT,
		.evbit = { BIT_MASK(EV_SW) },
	},
	{ },
};

static struct input_handler xiaomi_kb_lid_handler = {
	.event = xiaomi_kb_lid_event,
	.match = xiaomi_kb_lid_match,
	.connect = xiaomi_kb_lid_connect,
	.disconnect = xiaomi_kb_lid_disconnect,
	.name = "xiaomi-kb-lid",
	.id_table = xiaomi_kb_lid_ids,
};

/*******************************************************
Description:
	xiami pad keyboard driver probe function.

return:
	Executive outcomes. 0---succeed. negative---failed
*******************************************************/
static int xiaomi_keyboard_probe(struct platform_device *pdev)
{
	struct xiaomi_keyboard_platdata *pdata;
	int ret;

	mdata = kzalloc(sizeof(struct xiaomi_keyboard_data), GFP_KERNEL);
	if (!mdata) {
		MI_KB_ERR("Alloc Memory for xiaomi_keyboard_data failed\n");
		return -ENOMEM;
	}

	pdata = devm_kzalloc(&pdev->dev,
			     sizeof(struct xiaomi_keyboard_platdata),
			     GFP_KERNEL);
	if (!pdata) {
		MI_KB_ERR("Alloc Memory for xiaomi_keyboard_platdata failed\n");
		ret = -ENOMEM;
		goto err_free_mdata;
	}

	mdata->pdev = pdev;
	mdata->pdata = pdata;
	mutex_init(&mdata->lock);
	INIT_WORK(&mdata->state_work, keyboard_state_work);

	ret = xiaomi_keyboard_parse_dt(&pdev->dev);
	if (ret) {
		MI_KB_ERR("parse device tree failed\n");
		goto err_free_mdata;
	}

	ret = xiaomi_keyboard_pinctrl_init(&pdev->dev);
	if (ret) {
		MI_KB_ERR("Pinctrl init failed\n");
		goto err_free_mdata;
	}

	ret = xiaomi_keyboard_gpio_config(mdata->pdata, &pdev->dev);
	if (ret) {
		MI_KB_ERR("set gpio config failed\n");
		goto err_free_mdata;
	}

	/*
	 * usb_2_hsphy's default pinctrl state powers the cover at boot and
	 * usbhid enumerates it before modules.load runs.  Keep vdd/rst low
	 * for at least 20 ms so the USB host observes the disconnect and
	 * re-enumerates the HID interfaces with hid-xiaomi-keyboard loaded.
	 */
	msleep(20);

	mdata->powered_on = false;
	mdata->is_in_suspend = false;
	mdata->lid_is_closed = false;
	mdata->lid_sw_closed = false;
	mdata->screen_is_on = true;
	mdata->user_enabled = true;
	mdata->irq_wake_enabled = false;

	ret = sysfs_create_group(&mdata->pdev->dev.kobj,
				 &xiaomi_attribute_group);
	if (ret < 0) {
		MI_KB_ERR("Create sysfs group Failed\n");
		goto err_free_mdata;
	}

	mdata->drm_notif.notifier_call = keyboard_drm_notifier_callback;
	ret = mi_drm_register_client(&mdata->drm_notif);
	if (ret) {
		MI_KB_ERR("register drm_notifier failed. ret=%d\n", ret);
		goto err_sysfs_remove;
	}

	xiaomi_kb_lid_handler.private = mdata;
	ret = input_register_handler(&xiaomi_kb_lid_handler);
	if (ret) {
		MI_KB_ERR("register lid input handler failed. ret=%d\n", ret);
		goto err_drm_unreg;
	}

	ret = device_init_wakeup(&pdev->dev, true);
	if (ret)
		MI_KB_ERR("device_init_wakeup failed. ret=%d\n", ret);

	/*
	 * Apply the initial power state now, so the keyboard MCU is up and
	 * enumerated well before the first system suspend. Otherwise it powers
	 * on during the screen-blank that precedes suspend and its freshly
	 * armed wake IRQ fires, aborting s2idle.
	 */
	schedule_work(&mdata->state_work);

	return 0;

err_drm_unreg:
	xiaomi_kb_lid_handler.private = NULL;
	mi_drm_unregister_client(&mdata->drm_notif);
	cancel_work_sync(&mdata->state_work);
err_sysfs_remove:
	sysfs_remove_group(&mdata->pdev->dev.kobj, &xiaomi_attribute_group);
err_free_mdata:
	mutex_destroy(&mdata->lock);
	kfree(mdata);
	mdata = NULL;
	MI_KB_ERR("Failed\n");
	return ret;
}

static void xiaomi_keyboard_remove(struct platform_device *pdev)
{
	device_init_wakeup(&pdev->dev, false);
	input_unregister_handler(&xiaomi_kb_lid_handler);
	xiaomi_kb_lid_handler.private = NULL;
	mi_drm_unregister_client(&mdata->drm_notif);
	sysfs_remove_group(&mdata->pdev->dev.kobj, &xiaomi_attribute_group);
	cancel_work_sync(&mdata->state_work);

	mutex_lock(&mdata->lock);
	if (mdata->powered_on) {
		xiaomi_keyboard_connection_change(false);
		if (xiaomi_keyboard_resetup_gpio(mdata->pdata) < 0)
			MI_KB_ERR("resetup gpio failed\n");
		mdata->powered_on = false;
	}
	if (mdata->irq > 0) {
		free_irq(mdata->irq, mdata);
		mdata->irq = 0;
	}
	xiaomi_keyboard_power_off();
	mutex_unlock(&mdata->lock);

	mutex_destroy(&mdata->lock);
	kfree(mdata);
	mdata = NULL;
}

#ifdef CONFIG_OF
static const struct of_device_id xiaomi_keyboard_dt_match[] = {
	{ .compatible = "xiaomi,keyboard" },
	{},
};
MODULE_DEVICE_TABLE(of, xiaomi_keyboard_dt_match);
#endif

static const struct platform_device_id xiaomi_keyboard_driver_ids[] = {
	{
		.name = "xiaomi-keyboard",
		.driver_data = 0,
	},
	{}
};
MODULE_DEVICE_TABLE(platform, xiaomi_keyboard_driver_ids);

static struct platform_driver xiaomi_keyboard_driver = {
	.probe        = xiaomi_keyboard_probe,
	.remove       = xiaomi_keyboard_remove,
	.driver       = {
		.name = "xiaomi-keyboard",
		.of_match_table = of_match_ptr(xiaomi_keyboard_dt_match),
		.pm = &xiaomi_keyboard_pm_ops,
	},
	.id_table     = xiaomi_keyboard_driver_ids,
};

module_platform_driver(xiaomi_keyboard_driver);

MODULE_DESCRIPTION("Xiaomi Keyboard Control-driver");
MODULE_AUTHOR("Tonghui Wang<wangtonghui@xiaomi.com>");
MODULE_LICENSE("GPL");
