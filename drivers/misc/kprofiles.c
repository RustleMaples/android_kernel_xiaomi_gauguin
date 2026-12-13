// SPDX-License-Identifier: GPL-2.0
/*
 * Kprofiles - In-kernel performance/power profile manager for gauguin (SM7225)
 *
 * Modes:
 *   0 = Disabled
 *   1 = Battery (auto-applied on screen off when auto_kprofiles=Y)
 *   2 = Balanced (default)
 *   3 = Performance
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/notifier.h>
#include <linux/kprofiles.h>
#include <drm/drm_notifier_mi.h>

static bool screen_on = true;

static bool auto_kprofiles = true;
module_param(auto_kprofiles, bool, 0664);

static unsigned int kp_mode = 2;
module_param(kp_mode, uint, 0664);

unsigned int active_mode(void)
{
	unsigned int mode = READ_ONCE(kp_mode);

	if (mode > 3)
		return 2;

	if (READ_ONCE(auto_kprofiles) && !READ_ONCE(screen_on) && mode != 0)
		return 1;

	return mode;
}
EXPORT_SYMBOL(active_mode);

static int kp_drm_notifier_cb(struct notifier_block *nb,
			      unsigned long event, void *data)
{
	struct mi_drm_notifier *evdata = data;
	int *blank;

	if (!evdata || !evdata->data)
		return NOTIFY_OK;

	if (event != MI_DRM_EVENT_BLANK)
		return NOTIFY_OK;

	blank = evdata->data;
	if (*blank == MI_DRM_BLANK_UNBLANK)
		WRITE_ONCE(screen_on, true);
	else if (*blank == MI_DRM_BLANK_POWERDOWN ||
		 *blank == MI_DRM_BLANK_LP1 ||
		 *blank == MI_DRM_BLANK_LP2)
		WRITE_ONCE(screen_on, false);

	return NOTIFY_OK;
}

static struct notifier_block kp_drm_nb = {
	.notifier_call = kp_drm_notifier_cb,
};

static int __init kprofiles_init(void)
{
	int ret;

	ret = mi_drm_register_client(&kp_drm_nb);
	if (ret)
		pr_warn("kprofiles: failed to register mi_drm notifier (%d)\n", ret);

	pr_info("kprofiles: initialized (mode=%u, auto=%d)\n",
		kp_mode, auto_kprofiles);
	return 0;
}
late_initcall(kprofiles_init);
