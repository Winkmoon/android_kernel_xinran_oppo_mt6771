// SPDX-License-Identifier: GPL-2.0
/*
 * Keep the OPPO "kernel version" page in sync with the kernel that is
 * actually running.
 *
 * OPPO Settings reads ro.build.kernel.id from /oppo_product/build.prop.
 * That file lives in a read-only product image and contains the value
 * from the stock build, so simply booting a newer kernel leaves the
 * version page stale.  The property is loaded by Android init through
 * regular read(2) calls, so rewrite its value while init reads the
 * product build.prop.  The replacement comes from UTS_RELEASE, which is
 * generated from the kernel version being built, so no version string is
 * hard-coded here.
 *
 * Local versions can change the length of UTS_RELEASE.  The read buffer
 * is adjusted for that case and the file offset is rewound by the number
 * of bytes that did not fit in a full read buffer, so the next read
 * continues at the correct original file position.
 */
#include <generated/utsrelease.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define OPPO_BUILD_PROP		"build.prop"
#define OPPO_BUILD_PROP_MAX	8192
#define OPPO_KERNEL_ID_PREFIX	"ro.build.kernel.id="
#define OPPO_KERNEL_ID_PREFIX_LEN \
	(sizeof(OPPO_KERNEL_ID_PREFIX) - 1)

struct oppo_kernel_id_read {
	char __user *buf;
	size_t count;
	loff_t *ppos;
	bool target;
};

static int oppo_kernel_id_entry(struct kretprobe_instance *ri,
				struct pt_regs *regs)
{
	struct oppo_kernel_id_read *ctx = (void *)ri->data;
	struct file *file = (struct file *)regs->regs[0];
	struct dentry *dentry;
	const char *parent;

	ctx->target = false;

	/* Only user reads need a buffer rewrite; kernel_read uses KERNEL_DS. */
	if (get_fs() == KERNEL_DS)
		return 0;

	if (!file || !file->f_path.dentry)
		return 0;

	dentry = file->f_path.dentry;
	if (strcmp(dentry->d_name.name, OPPO_BUILD_PROP))
		return 0;

	parent = dentry->d_parent ? dentry->d_parent->d_name.name : NULL;
	if (!parent)
		return 0;

	/*
	 * init sees the file as /oppo_product/build.prop.  The same image
	 * can also be reached through the product mount, so accept both
	 * names rather than depending on the mount layout.
	 */
	if (strcmp(parent, "oppo_product") && strcmp(parent, "product"))
		return 0;

	ctx->buf = (char __user *)regs->regs[1];
	ctx->count = (size_t)regs->regs[2];
	ctx->ppos = (loff_t *)regs->regs[3];
	if (!ctx->buf || ctx->count < OPPO_KERNEL_ID_PREFIX_LEN)
		return 0;

	ctx->target = true;
	return 0;
}

static int oppo_kernel_id_ret(struct kretprobe_instance *ri,
			      struct pt_regs *regs)
{
	struct oppo_kernel_id_read *ctx = (void *)ri->data;
	ssize_t ret = (ssize_t)regs->regs[0];
	size_t n, new_len, old_len, line_off, tail_off, tail_len;
	size_t out_len, copy_len, drop = 0;
	ssize_t delta;
	char *tmp, *prop, *value, *end;
	bool changed = false;

	if (!ctx->target || ret <= 0)
		return 0;

	/*
	 * A single property read is much smaller than this.  Skip larger
	 * reads instead of truncating data that does not fit in the buffer.
	 */
	if ((size_t)ret > OPPO_BUILD_PROP_MAX)
		return 0;

	n = min_t(size_t, (size_t)ret, ctx->count);
	n = min_t(size_t, n, OPPO_BUILD_PROP_MAX);
	if (n < OPPO_KERNEL_ID_PREFIX_LEN)
		return 0;

	new_len = strlen(UTS_RELEASE);
	if (new_len > ctx->count)
		return 0;

	tmp = kmalloc(n + new_len + 2, GFP_ATOMIC);
	if (!tmp)
		return 0;

	if (copy_from_user(tmp, ctx->buf, n)) {
		kfree(tmp);
		return 0;
	}
	tmp[n] = '\0';

	prop = strstr(tmp, OPPO_KERNEL_ID_PREFIX);
	if (!prop) {
		kfree(tmp);
		return 0;
	}

	line_off = prop - tmp;
	value = prop + OPPO_KERNEL_ID_PREFIX_LEN;
	end = value;
	while (*end && *end != '\n' && *end != '\r')
		end++;

	old_len = end - value;
	delta = (ssize_t)new_len - (ssize_t)old_len;
	tail_off = end - tmp;
	tail_len = n - tail_off;

	if (delta > 0) {
		out_len = n + (size_t)delta;
		if (out_len > ctx->count) {
			drop = out_len - ctx->count;
			out_len = ctx->count;
		}

		if (line_off + new_len > out_len)
			goto out_free;

		copy_len = out_len - (line_off + new_len);
		if (copy_len > tail_len)
			copy_len = tail_len;

		memmove(tmp + line_off + new_len, tmp + tail_off, copy_len);
		memcpy(tmp + line_off, UTS_RELEASE, new_len);
		changed = true;
	} else if (delta < 0) {
		out_len = n - (size_t)(-delta);
		if (line_off + new_len > out_len)
			goto out_free;

		copy_len = out_len - (line_off + new_len);
		if (copy_len > tail_len)
			copy_len = tail_len;

		memmove(tmp + line_off + new_len, tmp + tail_off, copy_len);
		memcpy(tmp + line_off, UTS_RELEASE, new_len);
		changed = true;
	} else {
		memcpy(tmp + line_off + OPPO_KERNEL_ID_PREFIX_LEN,
		       UTS_RELEASE, new_len);
		out_len = n;
		changed = true;
	}

	if (!changed)
		goto out_free;

	/*
	 * When the value grows and the original read was already full, the
	 * last "drop" bytes did not fit.  Rewind the file position so the
	 * next read returns them.  Without a position pointer this cannot
	 * be done safely, so leave the original buffer untouched.
	 */
	if (drop && !ctx->ppos)
		goto out_free;

	if (copy_to_user(ctx->buf, tmp, out_len))
		goto out_free;

	if (drop)
		*ctx->ppos -= drop;

	regs->regs[0] = out_len;
	pr_info_once("oppo_kernel_id: patched build.prop with %s\n",
		     UTS_RELEASE);

out_free:
	kfree(tmp);
	return 0;
}

static struct kretprobe oppo_kernel_id_probe = {
	.kp.symbol_name = "vfs_read",
	.entry_handler = oppo_kernel_id_entry,
	.handler = oppo_kernel_id_ret,
	.data_size = sizeof(struct oppo_kernel_id_read),
	.maxactive = 64,
};

static int __init oppo_kernel_id_init(void)
{
	int ret;

	ret = register_kretprobe(&oppo_kernel_id_probe);
	if (ret)
		pr_err("oppo_kernel_id: register kretprobe failed: %d\n", ret);

	return 0;
}
late_initcall(oppo_kernel_id_init);

static void __exit oppo_kernel_id_exit(void)
{
	unregister_kretprobe(&oppo_kernel_id_probe);
}
module_exit(oppo_kernel_id_exit);

MODULE_DESCRIPTION("OPPO product build.prop kernel version override");
MODULE_LICENSE("GPL v2");
