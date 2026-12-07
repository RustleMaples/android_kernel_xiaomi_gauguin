// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/sched.h>
#include <linux/pid.h>
#include <linux/rcupdate.h>
#include <linux/spinlock.h>
#include <linux/jiffies.h>
#include <linux/atomic.h>
#include <linux/string.h>
#include <linux/ctype.h>
#include <linux/ioctl.h>
#include <linux/mi_metis.h>

#define METIS_MAX_VIP_TIDS	32
#define METIS_PARAM_BUF_SZ	64

#define METIS_IOCTL_DYN_VIP		_IOW('U', 2, struct metis_boost_req)
#define METIS_IOCTL_BOOST_ACTION	_IO('U', 6)
#define METIS_IOCTL_BOOST_TASK		_IOW('U', 7, struct metis_boost_req)
#define METIS_IOCTL_CLUSTER_START	_IOW('U', 12, struct metis_boost_req)
#define METIS_IOCTL_CLUSTER_END		_IOW('U', 13, struct metis_boost_req)

struct metis_boost_req {
	s32 pid;
	s32 time_ms;
};

struct metis_str_param {
	char val[METIS_PARAM_BUF_SZ];
};

atomic_t metis_vip_link_enabled = ATOMIC_INIT(1);
EXPORT_SYMBOL_GPL(metis_vip_link_enabled);

atomic64_t metis_stat_binder_link = ATOMIC64_INIT(0);
EXPORT_SYMBOL_GPL(metis_stat_binder_link);

atomic64_t metis_stat_preempt_hit = ATOMIC64_INIT(0);
EXPORT_SYMBOL_GPL(metis_stat_preempt_hit);

atomic64_t metis_stat_big_place = ATOMIC64_INIT(0);
EXPORT_SYMBOL_GPL(metis_stat_big_place);

static atomic64_t stat_vip_set = ATOMIC64_INIT(0);
static atomic64_t stat_persist_vip = ATOMIC64_INIT(0);
static atomic64_t stat_ioctl_boost = ATOMIC64_INIT(0);
static atomic64_t stat_ioctl_cluster = ATOMIC64_INIT(0);
static atomic64_t stat_ioctl_dynvip = ATOMIC64_INIT(0);
static atomic64_t stat_touch_boost = ATOMIC64_INIT(0);
static atomic64_t stat_cold_start = ATOMIC64_INIT(0);

static atomic_t mi_boost_duration_ms = ATOMIC_INIT(80);
static atomic_t cold_start_tgid = ATOMIC_INIT(0);

static DEFINE_SPINLOCK(vip_table_lock);
static pid_t active_vip_tids[METIS_MAX_VIP_TIDS];
static int active_vip_count;

static DEFINE_SPINLOCK(param_store_lock);

static char metis_version_str[] = "4.0";

static void metis_mark_pid(pid_t pid, int bit, bool enable, unsigned int duration_ms)
{
	struct task_struct *p;
	unsigned long flags;

	if (pid <= 0)
		return;

	rcu_read_lock();
	p = find_task_by_vpid(pid);
	if (p) {
		if (enable) {
			if (duration_ms > 0) {
				duration_ms = min(duration_ms, 5000U);
				WRITE_ONCE(p->metis_boost_expire,
					   get_jiffies_64() + msecs_to_jiffies(duration_ms));
			}
			set_bit(bit, &p->metis_vip_flags);
		} else {
			clear_bit(bit, &p->metis_vip_flags);
			if (bit == METIS_VIP_BOOST_BIT || bit == METIS_VIP_BIG_BIT) {
				flags = READ_ONCE(p->metis_vip_flags);
				if (!(flags & (BIT(METIS_VIP_BOOST_BIT) | BIT(METIS_VIP_BIG_BIT))))
					WRITE_ONCE(p->metis_boost_expire, 0);
			}
		}
	}
	rcu_read_unlock();
}

static int metis_parse_tids(const char *buf, int *out, int max_n)
{
	const char *p = buf;
	int count = 0;

	if (!buf || max_n <= 0)
		return 0;

	while (*p && count < max_n) {
		long val = 0;
		bool neg = false;
		bool has_digit = false;

		while (*p && !isdigit((unsigned char)*p) && *p != '-')
			p++;

		if (!*p)
			break;

		if (*p == '-') {
			neg = true;
			p++;
			if (!isdigit((unsigned char)*p))
				continue;
		}

		while (*p && isdigit((unsigned char)*p)) {
			has_digit = true;
			if (val <= 100000000L)
				val = val * 10 + (*p - '0');
			p++;
		}

		if (has_digit) {
			if (neg)
				val = -val;
			out[count++] = (int)val;
		}
	}

	return count;
}

static int set_metis_persist_vip(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0) {
			metis_mark_pid(tids[i], METIS_VIP_PERSIST_BIT, true, 0);
			atomic64_inc(&stat_persist_vip);
		} else if (tids[i] < 0) {
			metis_mark_pid(-tids[i], METIS_VIP_PERSIST_BIT, false, 0);
		}
	}
	return 0;
}

static int get_metis_persist_vip(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%lld\n",
			 (long long)atomic64_read(&stat_persist_vip));
}

static const struct kernel_param_ops ops_metis_persist_vip = {
	.set = set_metis_persist_vip,
	.get = get_metis_persist_vip,
};

static int set_metis_viptask(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	pid_t old_tids[METIS_MAX_VIP_TIDS];
	pid_t new_tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int old_cnt = 0, new_cnt = 0, i;
	unsigned long flags;

	for (i = 0; i < n && new_cnt < METIS_MAX_VIP_TIDS; i++) {
		if (tids[i] > 0)
			new_tids[new_cnt++] = tids[i];
	}

	spin_lock_irqsave(&vip_table_lock, flags);
	old_cnt = active_vip_count;
	if (old_cnt > 0)
		memcpy(old_tids, active_vip_tids, old_cnt * sizeof(pid_t));
	active_vip_count = new_cnt;
	if (new_cnt > 0)
		memcpy(active_vip_tids, new_tids, new_cnt * sizeof(pid_t));
	spin_unlock_irqrestore(&vip_table_lock, flags);

	for (i = 0; i < old_cnt; i++)
		metis_mark_pid(old_tids[i], METIS_VIP_STATIC_BIT, false, 0);

	for (i = 0; i < new_cnt; i++) {
		metis_mark_pid(new_tids[i], METIS_VIP_STATIC_BIT, true, 0);
		atomic64_inc(&stat_vip_set);
	}

	return 0;
}

static int get_metis_viptask(char *buf, const struct kernel_param *kp)
{
	pid_t cur[METIS_MAX_VIP_TIDS];
	int cnt, i, len = 0;
	unsigned long flags;

	spin_lock_irqsave(&vip_table_lock, flags);
	cnt = active_vip_count;
	if (cnt > 0)
		memcpy(cur, active_vip_tids, cnt * sizeof(pid_t));
	spin_unlock_irqrestore(&vip_table_lock, flags);

	for (i = 0; i < cnt && len < PAGE_SIZE - 16; i++)
		len += scnprintf(buf + len, PAGE_SIZE - len, "%s%d", i ? ":" : "", cur[i]);
	len += scnprintf(buf + len, PAGE_SIZE - len, "\n");
	return len;
}

static const struct kernel_param_ops ops_metis_viptask = {
	.set = set_metis_viptask,
	.get = get_metis_viptask,
};

static int set_metis_add_prio(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0) {
			metis_mark_pid(tids[i], METIS_VIP_STATIC_BIT, true, 0);
			atomic64_inc(&stat_vip_set);
		}
	}
	return 0;
}

static int set_metis_del_prio(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0)
			metis_mark_pid(tids[i], METIS_VIP_STATIC_BIT, false, 0);
	}
	return 0;
}

static int set_metis_add_enq(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0) {
			metis_mark_pid(tids[i], METIS_VIP_BOOST_BIT, true, 1500);
			atomic64_inc(&stat_vip_set);
		}
	}
	return 0;
}

static int set_metis_del_enq(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0)
			metis_mark_pid(tids[i], METIS_VIP_BOOST_BIT, false, 0);
	}
	return 0;
}

static int set_metis_add_lit(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0)
			metis_mark_pid(tids[i], METIS_VIP_LIT_BIT, true, 0);
	}
	return 0;
}

static int set_metis_del_lit(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0)
			metis_mark_pid(tids[i], METIS_VIP_LIT_BIT, false, 0);
	}
	return 0;
}

static int get_metis_zero(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "0\n");
}

static const struct kernel_param_ops ops_metis_add_prio = { .set = set_metis_add_prio, .get = get_metis_zero };
static const struct kernel_param_ops ops_metis_del_prio = { .set = set_metis_del_prio, .get = get_metis_zero };
static const struct kernel_param_ops ops_metis_add_enq = { .set = set_metis_add_enq, .get = get_metis_zero };
static const struct kernel_param_ops ops_metis_del_enq = { .set = set_metis_del_enq, .get = get_metis_zero };
static const struct kernel_param_ops ops_metis_add_lit = { .set = set_metis_add_lit, .get = get_metis_zero };
static const struct kernel_param_ops ops_metis_del_lit = { .set = set_metis_del_lit, .get = get_metis_zero };

static int set_metis_boost_task(const char *buf, const struct kernel_param *kp)
{
	int vals[4];
	int n = metis_parse_tids(buf, vals, 4);

	if (n >= 1) {
		int pid = vals[0];
		int ms = (n >= 2) ? vals[1] : 800;

		if (pid > 0 && ms > 0) {
			metis_mark_pid(pid, METIS_VIP_BOOST_BIT, true, (unsigned int)ms);
			atomic64_inc(&stat_vip_set);
		} else if (pid != 0) {
			metis_mark_pid(pid < 0 ? -pid : pid, METIS_VIP_BOOST_BIT, false, 0);
		}
	}
	return 0;
}

static const struct kernel_param_ops ops_metis_boost_task = {
	.set = set_metis_boost_task,
	.get = get_metis_zero,
};

static int set_metis_cold_start(const char *buf, const struct kernel_param *kp)
{
	int vals[4];
	int n = metis_parse_tids(buf, vals, 4);
	int prev = atomic_read(&cold_start_tgid);

	if (n >= 1 && vals[0] > 0) {
		if (prev > 0 && prev != vals[0])
			metis_mark_pid(prev, METIS_VIP_BIG_BIT, false, 0);
		atomic_set(&cold_start_tgid, vals[0]);
		metis_mark_pid(vals[0], METIS_VIP_BIG_BIT, true, 1500);
		cpu_boost_kick(150);
		atomic64_inc(&stat_cold_start);
	} else {
		if (prev > 0)
			metis_mark_pid(prev, METIS_VIP_BIG_BIT, false, 0);
		atomic_set(&cold_start_tgid, 0);
	}
	return 0;
}

static int get_metis_cold_start(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&cold_start_tgid));
}

static const struct kernel_param_ops ops_metis_cold_start = {
	.set = set_metis_cold_start,
	.get = get_metis_cold_start,
};

static int set_metis_wakeup_task(const char *buf, const struct kernel_param *kp)
{
	int tids[METIS_MAX_VIP_TIDS];
	int n = metis_parse_tids(buf, tids, METIS_MAX_VIP_TIDS);
	int i;

	for (i = 0; i < n; i++) {
		if (tids[i] > 0) {
			metis_mark_pid(tids[i], METIS_VIP_BIG_BIT, true, 800);
			atomic64_inc(&stat_vip_set);
		}
	}
	return 0;
}

static const struct kernel_param_ops ops_metis_wakeup_task = {
	.set = set_metis_wakeup_task,
	.get = get_metis_zero,
};

static int set_metis_motion_event(const char *buf, const struct kernel_param *kp)
{
	int vals[2];
	int n = metis_parse_tids(buf, vals, 2);

	if (n >= 1 && vals[0] == 0) {
		cpu_boost_kick((unsigned int)atomic_read(&mi_boost_duration_ms));
		atomic64_inc(&stat_touch_boost);
	}
	return 0;
}

static const struct kernel_param_ops ops_metis_motion_event = {
	.set = set_metis_motion_event,
	.get = get_metis_zero,
};

static int set_metis_boost_duration(const char *buf, const struct kernel_param *kp)
{
	int vals[2];

	if (metis_parse_tids(buf, vals, 2) >= 1)
		atomic_set(&mi_boost_duration_ms, clamp(vals[0], 20, 500));
	return 0;
}

static int get_metis_boost_duration(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&mi_boost_duration_ms));
}

static const struct kernel_param_ops ops_metis_boost_duration = {
	.set = set_metis_boost_duration,
	.get = get_metis_boost_duration,
};

static int set_metis_vip_link(const char *buf, const struct kernel_param *kp)
{
	int vals[2];

	if (metis_parse_tids(buf, vals, 2) >= 1)
		atomic_set(&metis_vip_link_enabled, vals[0] ? 1 : 0);
	return 0;
}

static int get_metis_vip_link(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&metis_vip_link_enabled));
}

static const struct kernel_param_ops ops_metis_vip_link = {
	.set = set_metis_vip_link,
	.get = get_metis_vip_link,
};

static int get_metis_version(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%s\n", (const char *)kp->arg);
}

static const struct kernel_param_ops ops_metis_version = {
	.get = get_metis_version,
};

static int get_metis_stats(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE,
		"version=4.0 vip_set=%lld persist_vip=%lld binder_link=%lld "
		"preempt_hit=%lld big_place=%lld ioctl_boost=%lld ioctl_cluster=%lld "
		"ioctl_dynvip=%lld touch_boost=%lld cold_start=%lld\n",
		(long long)atomic64_read(&stat_vip_set),
		(long long)atomic64_read(&stat_persist_vip),
		(long long)atomic64_read(&metis_stat_binder_link),
		(long long)atomic64_read(&metis_stat_preempt_hit),
		(long long)atomic64_read(&metis_stat_big_place),
		(long long)atomic64_read(&stat_ioctl_boost),
		(long long)atomic64_read(&stat_ioctl_cluster),
		(long long)atomic64_read(&stat_ioctl_dynvip),
		(long long)atomic64_read(&stat_touch_boost),
		(long long)atomic64_read(&stat_cold_start));
}

static const struct kernel_param_ops ops_metis_stats = {
	.get = get_metis_stats,
};

static int set_metis_store(const char *buf, const struct kernel_param *kp)
{
	struct metis_str_param *sp = kp->arg;
	unsigned long flags;
	size_t len;

	if (!sp || !buf)
		return 0;

	spin_lock_irqsave(&param_store_lock, flags);
	strlcpy(sp->val, buf, METIS_PARAM_BUF_SZ);
	len = strlen(sp->val);
	while (len > 0 && (sp->val[len - 1] == '\n' || sp->val[len - 1] == '\r'))
		sp->val[--len] = '\0';
	spin_unlock_irqrestore(&param_store_lock, flags);
	return 0;
}

static int get_metis_store(char *buf, const struct kernel_param *kp)
{
	struct metis_str_param *sp = kp->arg;
	char tmp[METIS_PARAM_BUF_SZ];
	unsigned long flags;

	if (!sp)
		return 0;

	spin_lock_irqsave(&param_store_lock, flags);
	strlcpy(tmp, sp->val, METIS_PARAM_BUF_SZ);
	spin_unlock_irqrestore(&param_store_lock, flags);
	return scnprintf(buf, PAGE_SIZE, "%s\n", tmp);
}

static const struct kernel_param_ops ops_metis_store = {
	.set = set_metis_store,
	.get = get_metis_store,
};

#define METIS_STORE_PARAM(_name, _init) \
	static struct metis_str_param store_##_name = { .val = _init }; \
	module_param_cb(_name, &ops_metis_store, &store_##_name, 0664)

/* Functional HyperOS 4 Metis parameters */
module_param_cb(version, &ops_metis_version, metis_version_str, 0444);
module_param_cb(metis_stats, &ops_metis_stats, NULL, 0444);
module_param_cb(common_persist_vip_task, &ops_metis_persist_vip, NULL, 0664);
module_param_cb(mi_viptask, &ops_metis_viptask, NULL, 0664);
module_param_cb(metis_viptask, &ops_metis_viptask, NULL, 0664);
module_param_cb(add_mi_viptask_sched_priority, &ops_metis_add_prio, NULL, 0664);
module_param_cb(del_mi_viptask_sched_priority, &ops_metis_del_prio, NULL, 0664);
module_param_cb(add_mi_viptask_enqueue_boost, &ops_metis_add_enq, NULL, 0664);
module_param_cb(del_mi_viptask_enqueue_boost, &ops_metis_del_enq, NULL, 0664);
module_param_cb(add_mi_viptask_sched_lit_core, &ops_metis_add_lit, NULL, 0664);
module_param_cb(del_mi_viptask_sched_lit_core, &ops_metis_del_lit, NULL, 0664);
module_param_cb(boost_task, &ops_metis_boost_task, NULL, 0664);
module_param_cb(cold_start_app_tgid, &ops_metis_cold_start, NULL, 0664);
module_param_cb(metis_wakeup_task, &ops_metis_wakeup_task, NULL, 0664);
module_param_cb(trace_motion_event, &ops_metis_motion_event, NULL, 0664);
module_param_cb(mi_boost_duration, &ops_metis_boost_duration, NULL, 0664);
module_param_cb(vip_link_enable, &ops_metis_vip_link, NULL, 0664);

/* Stored compatibility HyperOS 4 parameters */
METIS_STORE_PARAM(sserver_tgid, "0");
METIS_STORE_PARAM(vip_link_async_binder, "1");
METIS_STORE_PARAM(mi_fboost_enable, "1");
METIS_STORE_PARAM(mi_freq_enable, "1");
METIS_STORE_PARAM(mi_link_enable, "1");
METIS_STORE_PARAM(mi_switch_enable, "1");
METIS_STORE_PARAM(mpc_fboost_enable, "0");
METIS_STORE_PARAM(is_break_enable, "0");
METIS_STORE_PARAM(thermal_break_enable, "0");
METIS_STORE_PARAM(mi_viptask_balance, "1");
METIS_STORE_PARAM(metis_schlat_enable, "1");
METIS_STORE_PARAM(metis_schlat_monitor, "0");
METIS_STORE_PARAM(metis_wakeup_enable, "1");
METIS_STORE_PARAM(speed_touch_enable, "1");
METIS_STORE_PARAM(force_viptask_select_rq, "0");
METIS_STORE_PARAM(force_cluster_sched_enable, "0");
METIS_STORE_PARAM(force_forbidden_walt_lb, "0");
METIS_STORE_PARAM(protect_cs, "1");
METIS_STORE_PARAM(limit_bgtask_sched, "0");
METIS_STORE_PARAM(in_perf_mod, "0");
METIS_STORE_PARAM(fperiod, "0");
METIS_STORE_PARAM(rt_binder_client, "0");
METIS_STORE_PARAM(buffer_tx_count, "0");
METIS_STORE_PARAM(mi_lock_blocked_pid, "0");
METIS_STORE_PARAM(min_cluster_freqs, "");
METIS_STORE_PARAM(user_min_freq, "");
METIS_STORE_PARAM(vip_prefer_freq, "");
METIS_STORE_PARAM(ip_prefer_cluster, "");
METIS_STORE_PARAM(render_prefer_cluster, "");
METIS_STORE_PARAM(stask_prefer_cluster, "");
METIS_STORE_PARAM(flt_enable_other, "0");

static int metis_open(struct inode *inode, struct file *file)
{
	return 0;
}

static int metis_release(struct inode *ignored, struct file *file)
{
	return 0;
}

static int metis_mmap(struct file *file, struct vm_area_struct *vma)
{
	return 0;
}

static long metis_ioctl(struct file *fp, unsigned int cmd,
			unsigned long arg)
{
	struct metis_boost_req req;

	switch (cmd) {
	case METIS_IOCTL_BOOST_ACTION:
		cpu_boost_kick((unsigned int)atomic_read(&mi_boost_duration_ms));
		atomic64_inc(&stat_ioctl_boost);
		return 0;

	case METIS_IOCTL_DYN_VIP:
		if (arg == 0) {
			cpu_boost_kick(50);
			atomic64_inc(&stat_touch_boost);
			return 0;
		}
		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.pid > 0 && req.time_ms > 0)
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, true,
				       min((unsigned int)req.time_ms, 3000U));
		else if (req.pid > 0)
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, false, 0);
		atomic64_inc(&stat_ioctl_dynvip);
		return 0;

	case METIS_IOCTL_BOOST_TASK:
		if (!arg)
			return 0;
		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.pid > 0 && req.time_ms > 0)
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, true,
				       min((unsigned int)req.time_ms, 3000U));
		else if (req.pid > 0)
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, false, 0);
		atomic64_inc(&stat_ioctl_boost);
		return 0;

	case METIS_IOCTL_CLUSTER_START:
		if (!arg)
			return 0;
		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.pid > 0) {
			unsigned int ms = (req.time_ms > 0) ?
				min((unsigned int)req.time_ms, 3000U) : 1000U;
			metis_mark_pid(req.pid, METIS_VIP_BIG_BIT, true, ms);
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, true, ms);
		}
		atomic64_inc(&stat_ioctl_cluster);
		return 0;

	case METIS_IOCTL_CLUSTER_END:
		if (!arg)
			return 0;
		if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
			return -EFAULT;
		if (req.pid > 0) {
			metis_mark_pid(req.pid, METIS_VIP_BIG_BIT, false, 0);
			metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, false, 0);
		}
		atomic64_inc(&stat_ioctl_cluster);
		return 0;

	default:
		if (_IOC_TYPE(cmd) == 'U' && _IOC_SIZE(cmd) == sizeof(req) && arg != 0) {
			if (copy_from_user(&req, (void __user *)arg, sizeof(req)))
				return -EFAULT;
			if (req.pid > 0 && req.time_ms > 0)
				metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, true,
					       min((unsigned int)req.time_ms, 3000U));
			else if (req.pid > 0)
				metis_mark_pid(req.pid, METIS_VIP_BOOST_BIT, false, 0);
			atomic64_inc(&stat_ioctl_dynvip);
		}
		return 0;
	}
}

static const struct file_operations metis_fops = {
	.owner = THIS_MODULE,
	.open = metis_open,
	.release = metis_release,
	.mmap = metis_mmap,
	.unlocked_ioctl = metis_ioctl,
	.compat_ioctl = metis_ioctl,
};

static struct miscdevice metis_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "metis",
	.fops = &metis_fops,
	.mode = 0666,
};

static int __init xiaomi_metis_init(void)
{
	return misc_register(&metis_misc);
}
late_initcall(xiaomi_metis_init);

MODULE_LICENSE("GPL");
