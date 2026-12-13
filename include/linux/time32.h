/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_TIME32_H
#define _LINUX_TIME32_H

#include <linux/types.h>

/*
 * Partial backport of the 5.10 time32 API carried by this tree.
 *
 * Only the legacy 32-bit timeval type is required so far: the 5.10
 * SO_RCVTIMEO/SO_SNDTIMEO compat handling in net/core/sock.c uses it.
 * Extend this header when more of the time32 interface is needed.
 */
struct old_timeval32 {
	s32	tv_sec;
	s32	tv_usec;
};

#endif /* _LINUX_TIME32_H */
