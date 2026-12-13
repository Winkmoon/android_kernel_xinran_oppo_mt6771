/* SPDX-License-Identifier: GPL-2.0 */
/* Minimal bpf_preload definitions for 4.14 (umd framework omitted).
 * Only the fields/ops used by kernel/bpf/inode.c are provided; the
 * actual preload UMD module is not built in this tree.
 */
#ifndef _BPF_PRELOAD_H
#define _BPF_PRELOAD_H

#include <linux/types.h>

struct file;
struct module;
struct bpf_link;

struct bpf_preload_info {
	const char *link_name;
	struct bpf_link *link;
};

/* Stand-in for struct umd_info (kernel/umd.c, 5.10): only tgid is used. */
struct bpf_preload_umd_info {
	struct file *pipe_to_umh;
	struct file *pipe_from_umh;
	pid_t tgid;
};

struct bpf_preload_ops {
	struct bpf_preload_umd_info info;
	int (*preload)(struct bpf_preload_info *);
	int (*finish)(void);
	struct module *owner;
};

extern struct bpf_preload_ops *bpf_preload_ops;

#define BPF_PRELOAD_LINKS 2

#endif /* _BPF_PRELOAD_H */
