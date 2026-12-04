// SPDX-License-Identifier: GPL-2.0-only
/*
 * Adreno Idler - Lightweight GPU idle downscaling helper for Adreno 619 (SM7225)
 * Based on Park Ju Hyung's adreno_idler algorithm, integrated with Kprofiles.
 */

#include <linux/module.h>
#include <linux/devfreq.h>
#include <linux/msm_adreno_devfreq.h>
#include <linux/kprofiles.h>

static unsigned long idleworkload = 5000;
module_param_named(adreno_idler_idleworkload, idleworkload, ulong, 0664);

static unsigned int idlewait = 20;
module_param_named(adreno_idler_idlewait, idlewait, uint, 0664);

static unsigned int downdifferential = 20;
module_param_named(adreno_idler_downdifferential, downdifferential, uint, 0664);

static bool adreno_idler_active = true;
module_param_named(adreno_idler_active, adreno_idler_active, bool, 0664);

static unsigned int idlecount;

int adreno_idler(struct devfreq_dev_status *stats, struct devfreq *devfreq,
		 unsigned long *freq)
{
	unsigned int mode;
	unsigned int eff_wait;
	unsigned long eff_workload;

	if (!adreno_idler_active)
		return 0;

	mode = active_mode();
	/* Never force-idle GPU in Kprofiles Performance mode */
	if (mode == 3) {
		idlecount = 0;
		return 0;
	}

	/* More responsive idle ramp-down in Battery mode */
	if (mode == 1) {
		eff_wait = idlewait > 5 ? idlewait / 2 : idlewait;
		eff_workload = idleworkload + (idleworkload / 2);
	} else {
		eff_wait = idlewait;
		eff_workload = idleworkload;
	}

	if (stats->busy_time < eff_workload) {
		idlecount++;
		if (*freq == devfreq->profile->freq_table[devfreq->profile->max_state - 1])
			return 1;

		if (idlecount >= eff_wait) {
			*freq = devfreq->profile->freq_table[devfreq->profile->max_state - 1];
			return 1;
		}
	} else {
		idlecount = 0;
	}

	return 0;
}
EXPORT_SYMBOL(adreno_idler);
