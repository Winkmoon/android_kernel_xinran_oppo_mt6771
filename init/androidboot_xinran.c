// SPDX-License-Identifier: GPL-2.0
/*
 * AndroidBoot-Xinran: attribution and boot binding for the
 * android_kernel_oppo_mt6771 Lone-Trail port.
 *
 * This file is intentionally built only when CONFIG_ANDROIDBOOT_XINRAN
 * is enabled.  init/main.c references these entry points from the
 * Android boot path, so removing the configuration breaks the build,
 * and removing the early hook makes the late check panic.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>

#include <generated/compile.h>
#include <generated/utsrelease.h>

#define XINRAN_BOOT_MAGIC	"ANDROIDBOOT_XINRAN:Lone-Trail:MT6771"

static const char xinran_attribution[] __initconst =
	"AndroidBoot-Xinran: Lone-Trail MT6771 kernel port, original work by Xinran";

static char xinran_boot_magic[] __initdata = XINRAN_BOOT_MAGIC;
static bool xinran_boot_verified;

static void __init xinran_verify_magic(void)
{
	if (strcmp(xinran_boot_magic, XINRAN_BOOT_MAGIC))
		panic("AndroidBoot-Xinran: attribution marker corrupted\n");
}

void __init androidboot_xinran_early(void)
{
	xinran_verify_magic();
	xinran_boot_verified = true;

	pr_info("%s\n", xinran_attribution);
	pr_info("AndroidBoot-Xinran: boot hook verified for %s\n",
		UTS_RELEASE);
}

void __init androidboot_xinran_late(void)
{
	if (!xinran_boot_verified)
		panic("AndroidBoot-Xinran: early boot hook missing; CONFIG_ANDROIDBOOT_XINRAN must stay enabled\n");

	xinran_verify_magic();
	pr_info("AndroidBoot-Xinran: late verification passed\n");
}

static int androidboot_xinran_show(struct seq_file *m, void *v)
{
	seq_printf(m, "config: CONFIG_ANDROIDBOOT_XINRAN=y\n");
	seq_printf(m, "author: Xinran\n");
	seq_printf(m, "project: android_kernel_oppo_mt6771 Lone-Trail mod\n");
	seq_printf(m, "kernel: %s\n", UTS_RELEASE);
	seq_printf(m, "build: %s\n", UTS_VERSION);
	seq_printf(m, "verified: %s\n",
		   xinran_boot_verified ? "yes" : "no");
	return 0;
}

static int androidboot_xinran_open(struct inode *inode, struct file *file)
{
	return single_open(file, androidboot_xinran_show, NULL);
}

static const struct file_operations androidboot_xinran_fops = {
	.owner		= THIS_MODULE,
	.open		= androidboot_xinran_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};

static int __init androidboot_xinran_proc_init(void)
{
	if (!proc_create("androidboot_xinran", 0444, NULL,
			 &androidboot_xinran_fops))
		pr_warn("AndroidBoot-Xinran: failed to create /proc entry\n");
	return 0;
}
late_initcall(androidboot_xinran_proc_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AndroidBoot-Xinran attribution and boot binding");
