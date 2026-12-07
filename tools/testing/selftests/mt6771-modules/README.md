# MT6771 development module baseline

This directory validates an **unsigned module built against this exact 4.14
kernel configuration**. It does not implement Android 12 / Linux 5.10 binary
module compatibility.

The android10-DEV defconfig disables CONFIG_MODULE_SIG, including forced
verification and automatic signing. CONFIG_MODVERSIONS remains enabled and
CONFIG_MODULE_FORCE_LOAD remains disabled. The normal 4.14 loader still has
its historical empty-`__versions` warning-only behavior; these settings alone
must not be interpreted as a guarantee that all incompatible objects are
rejected. No CRC/vermagic bypass is added by this change.

## Build and inspect

The android11 build workflow accepts `branch=android10-DEV` and
`module_probe=true`. It first builds the kernel, then builds the probe with the
same output directory/configuration and LLVM toolchain. A separate
`Module_Validation-<source SHA>` artifact contains:

- the unsigned `mt6771_module_probe.ko`;
- the effective kernel configuration and Module.symvers;
- `probe.json`: actual `struct module`, `cred`, and `task_struct` sizes/offsets,
  module CRCs, vermagic, and symbol resolution against Module.symvers;
- `build-info.json`: source SHA, Image SHA-256, and explicit runtime-test status;
- the standalone `inspect_module.py` ELF inspector.

The CI verifies that signing is disabled, module CRC checking is enabled, the
probe contains `module_layout` version information, all imported symbols are
exported by the target, and the probe CRCs agree with Module.symvers. This is a
build/static check, not a device load test.

For a manual external-module build, copy the Makefile and C file to a separate
module directory and invoke the kernel's normal `make O=out M=<absolute path>
modules` command with exactly the same ARCH/toolchain arguments used to build
the kernel. Inspect the result with:

```
python3 inspect_module.py mt6771_module_probe.ko --symvers Module.symvers \
    --require-target-probe --output probe.json
```

Only after booting the matching Image, an explicit runtime test consists of
loading this probe, observing its `unsigned target-ABI module initialized`
message, unloading it, and checking for `unloaded` without an oops. A probe
from this build is not evidence about arbitrary 5.10 modules.

## First requested target: official KernelSU v3.3.1

Pinned source: `tiann/KernelSU` commit
`0c0fdb960178fa12d80d6cbcfdcb6ad8be6a865d`.

Release asset:
https://github.com/tiann/KernelSU/releases/download/v3.3.1/lkm-aarch64-android12-5.10_kernelsu.ko

SHA-256:
`11373ebe84e2ff1848b0e075f6ad325b96f298f19c45db5c180a48119e476256`

The asset has `vermagic=5.10.252-dirty SMP preempt mod_unload modversions aarch64`,
226 undefined symbols, a 1024-byte module structure, and an intentionally empty
`__versions` section. Therefore it is incorrect to claim that observed CRC
values disagree: it carries no CRC records. The official ksuinit loader
resolves undefined symbols using kallsyms, rewrites them to absolute ELF
symbols, and can retry with modified vermagic. Ordinary insmod and this
specialized loading path are different.

Known incompatibilities extend beyond the loader:

- The asset has 222 ARM64 alternatives, including capability IDs 42 and 59.
  This vendor tree has ARM64_NCAPS=32 and treats IDs at or above that boundary
  as callback alternatives. The 5.10 instruction replacements cannot be
  passed to that code as callbacks.
- The asset's jump table contains 187 relative 16-byte entries (2992 bytes).
  The current configuration has CONFIG_JUMP_LABEL disabled and will not
  process/update those static branches. Simply enabling the vendor jump-label
  implementation would not solve this: it expects absolute 24-byte entries.
- The vendor `cred.usage` is `atomic_long_t` (8 bytes on ARM64); Android12-5.10
  uses `atomic_t` (4 bytes). This changes credential field offsets accessed
  directly by the precompiled code.
- Module structure layout, CFI runtime, syscall wrappers, and private SELinux
  interfaces differ. Finding a symbol name does not verify its calling
  convention or the structures it uses.

These are not fixed by adopting a newer genksyms CRC algorithm, changing
vermagic, exporting extra names, or returning success from version checks.
Loading this unadapted asset can fail or crash before its module init routine.
No runtime load of the official asset is claimed or automated here.

The existing workflow still integrates built-in rksu. An official KernelSU LKM
experiment also needs a separately prepared kernel without a competing
built-in KernelSU. A source port rebuilt for 4.14 is a separate deliverable
from compatibility with the unchanged official 5.10 release binary. Official
non-GKI support ended after v0.9.5:
https://kernelsu.org/guide/how-to-integrate-for-non-gki.html
