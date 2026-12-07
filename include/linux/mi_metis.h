/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_MI_METIS_H
#define _LINUX_MI_METIS_H

#include <linux/types.h>
#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/jiffies.h>
#include <linux/sched.h>

#define METIS_VIP_PERSIST_BIT	0
#define METIS_VIP_STATIC_BIT	1
#define METIS_VIP_BOOST_BIT	2
#define METIS_VIP_BIG_BIT	3
#define METIS_VIP_BINDER_BIT	4
#define METIS_VIP_LIT_BIT	5

#define METIS_VIP_UCLAMP_MIN	307
#define METIS_BIG_UCLAMP_MIN	512

#ifdef CONFIG_CPU_BOOST
extern void cpu_boost_kick(unsigned int duration_ms);
#else
static inline void cpu_boost_kick(unsigned int duration_ms) {}
#endif

#ifdef CONFIG_MI_METIS
extern atomic_t metis_vip_link_enabled;
extern atomic64_t metis_stat_binder_link;
extern atomic64_t metis_stat_preempt_hit;
extern atomic64_t metis_stat_big_place;

static inline int mi_metis_task_level(struct task_struct *p)
{
	unsigned long flags;
	u64 exp;

	if (unlikely(!p))
		return 0;

	flags = READ_ONCE(p->metis_vip_flags);
	if (likely(!flags))
		return 0;

	if (flags & BIT(METIS_VIP_LIT_BIT))
		return 0;

	if (flags & (BIT(METIS_VIP_BOOST_BIT) | BIT(METIS_VIP_BIG_BIT))) {
		exp = READ_ONCE(p->metis_boost_expire);
		if (exp && time_after64(get_jiffies_64(), exp)) {
			clear_bit(METIS_VIP_BOOST_BIT, &p->metis_vip_flags);
			clear_bit(METIS_VIP_BIG_BIT, &p->metis_vip_flags);
			flags &= ~(BIT(METIS_VIP_BOOST_BIT) | BIT(METIS_VIP_BIG_BIT));
		}
	}

	if (flags & BIT(METIS_VIP_BIG_BIT))
		return 2;

	if (flags & BIT(METIS_VIP_BOOST_BIT))
		return 2;

	if (flags & (BIT(METIS_VIP_PERSIST_BIT) |
		     BIT(METIS_VIP_STATIC_BIT) |
		     BIT(METIS_VIP_BINDER_BIT)))
		return 1;

	return 0;
}

static inline void mi_metis_set_binder_vip(struct task_struct *p)
{
	if (atomic_read(&metis_vip_link_enabled) &&
	    !test_and_set_bit(METIS_VIP_BINDER_BIT, &p->metis_vip_flags))
		atomic64_inc(&metis_stat_binder_link);
}

static inline void mi_metis_clear_binder_vip(struct task_struct *p)
{
	if (test_bit(METIS_VIP_BINDER_BIT, &p->metis_vip_flags))
		clear_bit(METIS_VIP_BINDER_BIT, &p->metis_vip_flags);
}

static inline bool mi_metis_vip_link_on(void)
{
	return atomic_read(&metis_vip_link_enabled) != 0;
}
#else
static inline int mi_metis_task_level(struct task_struct *p) { return 0; }
static inline void mi_metis_set_binder_vip(struct task_struct *p) {}
static inline void mi_metis_clear_binder_vip(struct task_struct *p) {}
static inline bool mi_metis_vip_link_on(void) { return false; }
#endif

#endif /* _LINUX_MI_METIS_H */
