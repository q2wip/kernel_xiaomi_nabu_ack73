// SPDX-License-Identifier: GPL-2.0-only
/*
 * Common /sys/touchpanel interface for Xiaomi touch drivers.
 *
 * Unlike the downstream 4.14 implementation, the nodes are created during
 * core_initcall so that vendor init can chown them and the Android userspace
 * HAL can restore its saved preferences before the touch driver module is
 * loaded.  Writes made before a driver registers its callbacks are kept in a
 * small cache and can be queried by the driver at probe time.
 */
#include <linux/export.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/mutex.h>
#include <linux/sysfs.h>
#include <linux/input/tp_common.h>

struct kobject *touchpanel_kobj;
EXPORT_SYMBOL_GPL(touchpanel_kobj);

enum tp_common_type {
	TP_COMMON_DOUBLE_TAP,
	TP_COMMON_FOD_STATUS,
	TP_COMMON_PEN,
	TP_COMMON_PEN_GEN2_FORCE,
	TP_COMMON_GAME_MODE,
	TP_COMMON_MAX,
};

static const char * const tp_common_names[TP_COMMON_MAX] = {
	[TP_COMMON_DOUBLE_TAP] = "double_tap",
	[TP_COMMON_FOD_STATUS] = "fod_status",
	[TP_COMMON_PEN] = "pen",
	[TP_COMMON_PEN_GEN2_FORCE] = "pen_gen2_force",
	[TP_COMMON_GAME_MODE] = "game_mode",
};

struct tp_common_entry {
	struct tp_common_ops *ops;
	int cached;
	struct kobj_attribute attr;
};

static struct tp_common_entry tp_entries[TP_COMMON_MAX];
static DEFINE_MUTEX(tp_common_lock);

static ssize_t tp_common_show(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	struct tp_common_entry *entry =
		container_of(attr, struct tp_common_entry, attr);
	ssize_t ret;

	mutex_lock(&tp_common_lock);
	if (entry->ops && entry->ops->show)
		ret = entry->ops->show(kobj, attr, buf);
	else
		ret = sprintf(buf, "%d\n", entry->cached);
	mutex_unlock(&tp_common_lock);

	return ret;
}

static ssize_t tp_common_store(struct kobject *kobj,
			       struct kobj_attribute *attr, const char *buf,
			       size_t count)
{
	struct tp_common_entry *entry =
		container_of(attr, struct tp_common_entry, attr);
	ssize_t ret;
	int val;

	mutex_lock(&tp_common_lock);
	if (entry->ops && entry->ops->store) {
		ret = entry->ops->store(kobj, attr, buf, count);
	} else {
		ret = kstrtoint(buf, 10, &val);
		if (!ret) {
			entry->cached = !!val;
			ret = count;
		}
	}
	mutex_unlock(&tp_common_lock);

	return ret;
}

static int tp_common_set_ops(enum tp_common_type type,
			     struct tp_common_ops *ops)
{
	struct tp_common_entry *entry = &tp_entries[type];

	if (!touchpanel_kobj)
		return -ENODEV;

	mutex_lock(&tp_common_lock);
	entry->ops = ops;
	mutex_unlock(&tp_common_lock);

	return 0;
}

static int tp_common_get_cached(enum tp_common_type type)
{
	int val;

	mutex_lock(&tp_common_lock);
	val = tp_entries[type].cached;
	mutex_unlock(&tp_common_lock);

	return val;
}

#define TP_COMMON_SET_FOPS(name, type)                                         \
	int tp_common_set_##name##_ops(struct tp_common_ops *ops)              \
	{                                                                      \
		return tp_common_set_ops(type, ops);                           \
	}                                                                      \
	EXPORT_SYMBOL_GPL(tp_common_set_##name##_ops)

#define TP_COMMON_GET(name, type)                                              \
	int tp_common_get_##name(void)                                         \
	{                                                                      \
		return tp_common_get_cached(type);                             \
	}                                                                      \
	EXPORT_SYMBOL_GPL(tp_common_get_##name)

TP_COMMON_SET_FOPS(double_tap, TP_COMMON_DOUBLE_TAP);
TP_COMMON_SET_FOPS(fod_status, TP_COMMON_FOD_STATUS);
TP_COMMON_SET_FOPS(pen, TP_COMMON_PEN);
TP_COMMON_SET_FOPS(pen_gen2_force, TP_COMMON_PEN_GEN2_FORCE);
TP_COMMON_SET_FOPS(game_mode, TP_COMMON_GAME_MODE);

TP_COMMON_GET(double_tap, TP_COMMON_DOUBLE_TAP);
TP_COMMON_GET(pen, TP_COMMON_PEN);
TP_COMMON_GET(pen_gen2_force, TP_COMMON_PEN_GEN2_FORCE);
TP_COMMON_GET(game_mode, TP_COMMON_GAME_MODE);

static int __init tp_common_init(void)
{
	int i, ret;

	touchpanel_kobj = kobject_create_and_add("touchpanel", NULL);
	if (!touchpanel_kobj)
		return -ENOMEM;

	for (i = 0; i < TP_COMMON_MAX; i++) {
		struct tp_common_entry *entry = &tp_entries[i];

		entry->attr.attr.name = tp_common_names[i];
		entry->attr.attr.mode = 0644;
		entry->attr.show = tp_common_show;
		entry->attr.store = tp_common_store;
		ret = sysfs_create_file(touchpanel_kobj, &entry->attr.attr);
		if (ret) {
			while (--i >= 0)
				sysfs_remove_file(touchpanel_kobj,
						  &tp_entries[i].attr.attr);
			kobject_put(touchpanel_kobj);
			touchpanel_kobj = NULL;
			return ret;
		}
	}

	/*
	 * Pen input is enabled by default in the current 7.3 touch driver.
	 * Keep the pre-driver cache consistent with that default.
	 */
	tp_entries[TP_COMMON_PEN].cached = 1;

	return 0;
}
core_initcall(tp_common_init);
