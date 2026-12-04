// SPDX-License-Identifier: GPL-2.0
/*
 * Boeffla generic wakelock blocker (clean minimal port for Linux 4.19)
 *
 * Exposes /sys/class/misc/boeffla_wakelock_blocker/wakelock_blocker
 * Semicolon-separated list of kernel wakelock names to block (empty by default).
 */

#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/device.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/spinlock.h>

#define BOEFFLA_WL_BLOCKER_VERSION "1.1.0-gauguin"
#define LENGTH_LIST_WL 1024
#define LENGTH_LIST_WL_SEARCH (LENGTH_LIST_WL + 4)

static DEFINE_SPINLOCK(wl_blocker_lock);
static char list_wl[LENGTH_LIST_WL] = {0};
static char list_wl_search[LENGTH_LIST_WL_SEARCH] = {0};
static bool wl_blocker_active;
static bool wl_blocker_debug;

static void build_search_string(void)
{
	unsigned long flags;

	spin_lock_irqsave(&wl_blocker_lock, flags);
	if (list_wl[0] == '\0') {
		list_wl_search[0] = '\0';
		wl_blocker_active = false;
	} else {
		snprintf(list_wl_search, sizeof(list_wl_search), ";%s;", list_wl);
		wl_blocker_active = true;
	}
	spin_unlock_irqrestore(&wl_blocker_lock, flags);
}

bool boeffla_wl_is_blocked(const char *name)
{
	char needle[128];
	unsigned long flags;
	bool blocked = false;

	if (!wl_blocker_active || !name || name[0] == '\0')
		return false;

	if (snprintf(needle, sizeof(needle), ";%s;", name) >= sizeof(needle))
		return false;

	spin_lock_irqsave(&wl_blocker_lock, flags);
	if (wl_blocker_active && strstr(list_wl_search, needle))
		blocked = true;
	spin_unlock_irqrestore(&wl_blocker_lock, flags);

	if (blocked && wl_blocker_debug)
		pr_info("boeffla_wl_blocker: blocked wakelock '%s'\n", name);

	return blocked;
}
EXPORT_SYMBOL(boeffla_wl_is_blocked);

static ssize_t wakelock_blocker_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	unsigned long flags;
	ssize_t ret;

	spin_lock_irqsave(&wl_blocker_lock, flags);
	ret = scnprintf(buf, PAGE_SIZE, "%s\n", list_wl);
	spin_unlock_irqrestore(&wl_blocker_lock, flags);
	return ret;
}

static ssize_t wakelock_blocker_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t n)
{
	size_t len = n;
	unsigned long flags;

	while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' '))
		len--;

	if (len >= LENGTH_LIST_WL)
		return -EINVAL;

	spin_lock_irqsave(&wl_blocker_lock, flags);
	memcpy(list_wl, buf, len);
	list_wl[len] = '\0';
	spin_unlock_irqrestore(&wl_blocker_lock, flags);

	build_search_string();
	return n;
}

static ssize_t debug_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%u\n", wl_blocker_debug ? 1 : 0);
}

static ssize_t debug_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t n)
{
	unsigned int val;

	if (kstrtouint(buf, 10, &val))
		return -EINVAL;

	wl_blocker_debug = (val != 0);
	return n;
}

static ssize_t version_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%s\n", BOEFFLA_WL_BLOCKER_VERSION);
}

static DEVICE_ATTR_RW(wakelock_blocker);
static DEVICE_ATTR_RW(debug);
static DEVICE_ATTR_RO(version);

static struct attribute *boeffla_wl_blocker_attrs[] = {
	&dev_attr_wakelock_blocker.attr,
	&dev_attr_debug.attr,
	&dev_attr_version.attr,
	NULL,
};

static const struct attribute_group boeffla_wl_blocker_group = {
	.attrs = boeffla_wl_blocker_attrs,
};

static struct miscdevice boeffla_wl_blocker_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "boeffla_wakelock_blocker",
};

static int __init boeffla_wl_blocker_init(void)
{
	int ret;

	ret = misc_register(&boeffla_wl_blocker_device);
	if (ret) {
		pr_err("boeffla_wl_blocker: misc_register failed (%d)\n", ret);
		return ret;
	}

	ret = sysfs_create_group(&boeffla_wl_blocker_device.this_device->kobj,
				 &boeffla_wl_blocker_group);
	if (ret) {
		pr_err("boeffla_wl_blocker: sysfs_create_group failed (%d)\n", ret);
		misc_deregister(&boeffla_wl_blocker_device);
		return ret;
	}

	pr_info("boeffla_wl_blocker: initialized (%s)\n", BOEFFLA_WL_BLOCKER_VERSION);
	return 0;
}
late_initcall(boeffla_wl_blocker_init);
