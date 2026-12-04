/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_KPROFILES_H
#define _LINUX_KPROFILES_H

#ifdef CONFIG_KPROFILES
unsigned int active_mode(void);
#else
static inline unsigned int active_mode(void)
{
	return 0;
}
#endif

#endif /* _LINUX_KPROFILES_H */
