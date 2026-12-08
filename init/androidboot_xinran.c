// SPDX-License-Identifier: GPL-2.0
/*
 * AndroidBoot-Xinran: attribution and boot binding for the
 * android_kernel_oppo_mt6771 Lone-Trail port.
 *
 * This file is intentionally built only when CONFIG_ANDROIDBOOT_XINRAN
 * is enabled.  It owns the real constructor/initcall execution chain
 * moved out of init/main.c: do_pre_smp_initcalls(), do_basic_setup(),
 * do_initcalls(), do_ctors() and repair_env_string().  init/main.c
 * calls these from the Android boot path, so removing this file or its
 * configuration leaves the boot path unresolved.  Removing the early
 * hook makes the late check panic.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/cpuset.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/moduleparam.h>
#include <linux/shmem_fs.h>
#include <linux/umh.h>
#include <linux/utsname.h>

#include <asm/sections.h>

#include <generated/utsrelease.h>

#ifdef CONFIG_MTK_RAM_CONSOLE
#include <mt-plat/mtk_ram_console.h>
#endif

#ifdef OPLUS_FEATURE_PHOENIX
#include "../drivers/soc/oplus/system/oppo_phoenix/oppo_phoenix.h"
#endif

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
	seq_printf(m, "build: %s\n", init_uts_ns.name.version);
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

/*
 * The following boot-critical code was moved out of init/main.c.  It is
 * not an empty canary: these are the real constructor and initcall
 * execution paths.  If this file is removed, driver_init(), the initcall
 * levels, constructors and SMP pre-initcalls never run.
 */
extern char *initcall_command_line;

/* Change NUL term back to "=", to make "param" the whole string. */
int __init repair_env_string(char *param, char *val,
			     const char *unused, void *arg)
{
	if (val) {
		/* param=val or param="val"? */
		if (val == param + strlen(param) + 1)
			val[-1] = '=';
		else if (val == param + strlen(param) + 2) {
			val[-2] = '=';
			memmove(val - 1, val, strlen(val) + 1);
			val--;
		} else
			BUG();
	}
	return 0;
}

/* Call all constructor functions linked into the kernel. */
static void __init do_ctors(void)
{
#ifdef CONFIG_CONSTRUCTORS
	ctor_fn_t *fn = (ctor_fn_t *)__ctors_start;

	for (; fn < (ctor_fn_t *)__ctors_end; fn++)
		(*fn)();
#endif
}

extern initcall_t __initcall_start[];
extern initcall_t __initcall0_start[];
extern initcall_t __initcall1_start[];
extern initcall_t __initcall2_start[];
extern initcall_t __initcall3_start[];
extern initcall_t __initcall4_start[];
extern initcall_t __initcall5_start[];
extern initcall_t __initcall6_start[];
extern initcall_t __initcall7_start[];
extern initcall_t __initcall_end[];

static initcall_t *initcall_levels[] __initdata = {
	__initcall0_start,
	__initcall1_start,
	__initcall2_start,
	__initcall3_start,
	__initcall4_start,
	__initcall5_start,
	__initcall6_start,
	__initcall7_start,
	__initcall_end,
};

/* Keep these in sync with initcalls in include/linux/init.h */
static char *initcall_level_names[] __initdata = {
	"early",
	"core",
	"postcore",
	"arch",
	"subsys",
	"fs",
	"device",
	"late",
};

static void __init do_initcall_level(int level)
{
	initcall_t *fn;

	strcpy(initcall_command_line, saved_command_line);
	parse_args(initcall_level_names[level],
		   initcall_command_line, __start___param,
		   __stop___param - __start___param,
		   level, level,
		   NULL, &repair_env_string);

	for (fn = initcall_levels[level]; fn < initcall_levels[level + 1];
	     fn++)
		do_one_initcall(*fn);
}

static void __init do_initcalls(void)
{
	int level;

	for (level = 0; level < ARRAY_SIZE(initcall_levels) - 1; level++)
		do_initcall_level(level);
#ifdef CONFIG_MTK_RAM_CONSOLE
	aee_rr_rec_last_init_func(~(unsigned long)(0));
#endif
}

/*
 * Ok, the machine is now initialized. None of the devices
 * have been touched yet, but the CPU subsystem is up and
 * running, and memory and process management works.
 *
 * Now we can finally start doing some real work..
 */
void __init do_basic_setup(void)
{
	cpuset_init_smp();
	shmem_init();
	driver_init();
#ifdef OPLUS_FEATURE_PHOENIX
	if (phx_set_boot_stage)
		phx_set_boot_stage(KERNEL_DRIVER_INIT_DONE);
#endif
	init_irq_proc();
	do_ctors();
	usermodehelper_enable();
	do_initcalls();
#ifdef OPLUS_FEATURE_PHOENIX
	if (phx_set_boot_stage)
		phx_set_boot_stage(KERNEL_DO_INITCALLS_DONE);
#endif
}

void __init do_pre_smp_initcalls(void)
{
	initcall_t *fn;

	for (fn = __initcall_start; fn < __initcall0_start; fn++)
		do_one_initcall(*fn);
}

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("AndroidBoot-Xinran attribution and boot binding");
