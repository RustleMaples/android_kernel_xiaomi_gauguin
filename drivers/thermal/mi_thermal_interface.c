// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal Xiaomi thermal_message sysfs compatibility interface for HyperOS 4
 *
 * Exposes /sys/class/thermal/thermal_message/{board_sensor_temp,sconfig,...}
 * backed by real Qualcomm thermal zones so PowerUtils / ThermalResourceMonitor
 * read actual board temperature instead of throwing ENOENT every 5 seconds.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/thermal.h>
#include <linux/string.h>

static struct device *mi_thermal_dev;
static int mi_sconfig = 10;
static int mi_temp_state;
static int mi_balance_mode;
static int mi_market_download_limit;
static int mi_modem_limit;
static char mi_boost_buf[64] = "0";

static const char * const board_zone_candidates[] = {
	"quiet-therm-adc",
	"xo-therm-adc",
	"skin-msm-therm-adc",
	"pa-therm0-adc",
	"battery",
	NULL
};

static int read_board_temp_mc(void)
{
	struct thermal_zone_device *tzd;
	int temp = 28000;
	int i;

	for (i = 0; board_zone_candidates[i]; i++) {
		tzd = thermal_zone_get_zone_by_name(board_zone_candidates[i]);
		if (!IS_ERR(tzd) && thermal_zone_get_temp(tzd, &temp) == 0)
			return temp;
	}
	return temp;
}

static ssize_t board_sensor_temp_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", read_board_temp_mc());
}

static ssize_t board_sensor_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "quiet-therm-adc\n");
}

static ssize_t sconfig_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", mi_sconfig);
}

static ssize_t sconfig_store(struct device *dev,
			     struct device_attribute *attr,
			     const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	mi_sconfig = val;
	return count;
}

static ssize_t temp_state_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", mi_temp_state);
}

static ssize_t temp_state_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	mi_temp_state = val;
	return count;
}

static ssize_t balance_mode_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", mi_balance_mode);
}

static ssize_t balance_mode_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	mi_balance_mode = val;
	return count;
}

static ssize_t market_download_limit_show(struct device *dev,
					  struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", mi_market_download_limit);
}

static ssize_t market_download_limit_store(struct device *dev,
					   struct device_attribute *attr,
					   const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	mi_market_download_limit = val;
	return count;
}

static ssize_t modem_limit_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", mi_modem_limit);
}

static ssize_t modem_limit_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 10, &val))
		return -EINVAL;
	mi_modem_limit = val;
	return count;
}

static ssize_t boost_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%s\n", mi_boost_buf);
}

static ssize_t boost_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t count)
{
	size_t len = min_t(size_t, count, sizeof(mi_boost_buf) - 1);

	memcpy(mi_boost_buf, buf, len);
	mi_boost_buf[len] = '\0';
	strim(mi_boost_buf);
	return count;
}

static DEVICE_ATTR_RO(board_sensor_temp);
static DEVICE_ATTR_RO(board_sensor);
static DEVICE_ATTR_RW(sconfig);
static DEVICE_ATTR_RW(temp_state);
static DEVICE_ATTR_RW(balance_mode);
static DEVICE_ATTR_RW(market_download_limit);
static DEVICE_ATTR_RW(modem_limit);
static DEVICE_ATTR_RW(boost);

static struct attribute *mi_thermal_attrs[] = {
	&dev_attr_board_sensor_temp.attr,
	&dev_attr_board_sensor.attr,
	&dev_attr_sconfig.attr,
	&dev_attr_temp_state.attr,
	&dev_attr_balance_mode.attr,
	&dev_attr_market_download_limit.attr,
	&dev_attr_modem_limit.attr,
	&dev_attr_boost.attr,
	NULL,
};

static const struct attribute_group mi_thermal_attr_group = {
	.attrs = mi_thermal_attrs,
};

extern struct class *thermal_class_get(void);

static int __init mi_thermal_interface_init(void)
{
	struct class *tclass = thermal_class_get();
	int ret;

	if (!tclass) {
		pr_warn("mi_thermal_interface: thermal_class not ready\n");
		return -ENODEV;
	}

	mi_thermal_dev = device_create(tclass, NULL, 0, NULL, "thermal_message");
	if (IS_ERR(mi_thermal_dev)) {
		ret = PTR_ERR(mi_thermal_dev);
		mi_thermal_dev = NULL;
		pr_err("mi_thermal_interface: device_create failed (%d)\n", ret);
		return ret;
	}

	ret = sysfs_create_group(&mi_thermal_dev->kobj, &mi_thermal_attr_group);
	if (ret) {
		pr_err("mi_thermal_interface: sysfs_create_group failed (%d)\n", ret);
		device_destroy(tclass, 0);
		mi_thermal_dev = NULL;
		return ret;
	}

	pr_info("mi_thermal_interface: /sys/class/thermal/thermal_message ready\n");
	return 0;
}
late_initcall(mi_thermal_interface_init);
