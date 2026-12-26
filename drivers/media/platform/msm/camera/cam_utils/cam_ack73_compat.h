/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Centralized ACK 7.3 compatibility helpers for Qualcomm Spectra Camera port.
 */
#ifndef _CAM_ACK73_COMPAT_H_
#define _CAM_ACK73_COMPAT_H_

#include <linux/types.h>
#include <linux/time64.h>
#include <linux/ktime.h>
#include <linux/of.h>
#include <linux/gpio.h>

/* Y2038-safe microsecond timestamp replacing removed kernel struct timeval */
struct cam_timeval {
	int64_t tv_sec;
	int64_t tv_usec;
};

/* Legacy struct gpio removed in Linux 7.3 even with CONFIG_GPIOLIB_LEGACY=y */
struct cam_gpio {
	unsigned int gpio;
	unsigned long flags;
	const char *label;
};

static inline void cam_gpio_free_array(const struct cam_gpio *array, size_t num)
{
	while (num--)
		gpio_free((array++)->gpio);
}

static inline int cam_of_gpio_count(const struct device_node *np)
{
	return of_count_phandle_with_args(np, "gpios", "#gpio-cells");
}

/* Vendor 4.14 clk_set_flags constants absent in mainline 7.3 clk framework */
#ifndef CLKFLAG_NORETAIN_MEM
#define CLKFLAG_NORETAIN_MEM    0
#endif
#ifndef CLKFLAG_NORETAIN_PERIPH
#define CLKFLAG_NORETAIN_PERIPH 0
#endif

#endif /* _CAM_ACK73_COMPAT_H_ */
