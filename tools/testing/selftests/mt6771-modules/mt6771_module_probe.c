// SPDX-License-Identifier: GPL-2.0
/* Build with the exact target kernel configuration; this is not a 5.10 shim. */
#include <linux/module.h>
#include <linux/cred.h>
#include <linux/sched.h>
#include <linux/stddef.h>

/* Read from the ELF file without executing the module. */
const u64 mt6771_module_abi[] __used __attribute__((section(".module_abi"))) = {
	0x4d544b4142490001ULL,
	sizeof(struct module),
	offsetof(struct module, init),
#ifdef CONFIG_MODULE_UNLOAD
	offsetof(struct module, exit),
#else
	~0ULL,
#endif
	sizeof(struct cred),
	offsetof(struct cred, uid),
	offsetof(struct cred, security),
	sizeof(struct task_struct),
	offsetof(struct task_struct, cred),
};

static int __init mt6771_module_probe_init(void)
{
	pr_info("mt6771_module_probe: unsigned target-ABI module initialized\n");
	return 0;
}

static void __exit mt6771_module_probe_exit(void)
{
	pr_info("mt6771_module_probe: unloaded\n");
}

module_init(mt6771_module_probe_init);
module_exit(mt6771_module_probe_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6771 development kernel module ABI probe");
