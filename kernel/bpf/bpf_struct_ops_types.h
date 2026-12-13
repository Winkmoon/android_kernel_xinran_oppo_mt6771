/* SPDX-License-Identifier: GPL-2.0 */
/* internal file - do not include directly */

#ifdef CONFIG_BPF_JIT
/*
 * BPF struct_ops for TCP congestion control needs net/ipv4/bpf_tcp_ca.c,
 * which is not backported yet.  Re-add BPF_STRUCT_OPS_TYPE(tcp_congestion_ops)
 * together with that file.
 */
#ifdef CONFIG_INET
#include <net/tcp.h>
#endif
#endif
