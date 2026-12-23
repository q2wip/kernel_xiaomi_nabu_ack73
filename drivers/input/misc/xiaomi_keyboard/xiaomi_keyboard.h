#ifndef __XIAOMI_KEYBOARD_H
#define __XIAOMI_KEYBOARD_H

#include <linux/types.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#define XIAOMI_KB_TAG "xiaomi-keyboard"
#define MI_KB_INFO(fmt, args...) \
	pr_info("[%s] %s %d: " fmt, XIAOMI_KB_TAG, __func__, __LINE__, ##args)
#define MI_KB_ERR(fmt, args...) \
	pr_err("[%s] %s %d: " fmt, XIAOMI_KB_TAG, __func__, __LINE__, ##args)

/*
 * The HID side lives in drivers/hid/hid-xiaomi/hid-xiaomi-keyboard.c and
 * exports this symbol. Keep the prototype driver-local instead of adding a
 * new global include/linux/input/usbkbd-xiaomi.h header.
 */
#if IS_ENABLED(CONFIG_HID_XIAOMI)
void xiaomi_keyboard_connection_change(bool connected);
#else
static inline void xiaomi_keyboard_connection_change(bool connected)
{
	(void)connected;
}
#endif

struct gpio_desc;
struct pinctrl;
struct pinctrl_state;

struct xiaomi_keyboard_platdata {
	struct gpio_desc *rst_gpio;
	struct gpio_desc *in_irq_gpio;
	struct gpio_desc *vdd_gpio;
};

struct xiaomi_keyboard_data {
	struct pinctrl *pinctrl;
	struct platform_device *pdev;
	struct pinctrl_state *pins_active;
	struct pinctrl_state *pins_suspend;
	struct notifier_block drm_notif;
	/* Single work applying the state below, serialized by lock */
	struct work_struct state_work;
	struct mutex lock;
	struct xiaomi_keyboard_platdata *pdata;

	int irq;
	bool irq_wake_enabled;
	bool lid_is_closed;
	/* Raw SW_LID state updated from the input handler (atomic context) */
	bool lid_sw_closed;
	/* Keyboard hardware currently powered on */
	bool powered_on;
	bool is_in_suspend;
	/* Enable switch set from userspace via sysfs */
	bool user_enabled;
	bool screen_is_on;
};
#endif
