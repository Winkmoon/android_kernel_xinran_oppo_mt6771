/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _NET_XDP_SOCK_H
#define _NET_XDP_SOCK_H

/*
 * AF_XDP (CONFIG_XDP_SOCKETS) has not been backported to this 4.14 tree.
 *
 * net/core/filter.c still carries the 5.10 XSKMAP plumbing, but all of it
 * is compiled out when CONFIG_XDP_SOCKETS is undefined.  The header only
 * has to exist for the unconditional include, so provide the forward
 * declaration here.  Add the real definitions together with the net/xdp
 * backend if AF_XDP is ever ported.
 */
struct xdp_sock;

#endif /* _NET_XDP_SOCK_H */
