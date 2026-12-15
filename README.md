# BakaSU / SUSFS patches for Linux 4.14

This branch stores the three original files supplied for the MT6771 kernel CI. They are preserved byte for byte. The build workflow lives on `android11` and checks out a fixed commit from this branch; updating this branch alone does not silently change builds.

Enable `integrate_bakasu` when dispatching that workflow. The default is false. The integration sequence is:

1. Append the requested KernelSU/SUSFS/KALLSYMS configuration block to `arch/arm64/configs/oppo6771_defconfig`.
2. Run the BakaSU `main` setup script in the kernel source root.
3. Apply `bakasu/4.14/susfs_patch_to_4.14.patch`.
4. Apply `bakasu/4.14/selinux_static_export.patch`.
5. Run `bakasu/4.14/susfs_inline_hook_patches.sh` in the kernel source root, then apply the separate `bakasu/4.14/inline-hook-4.14-fix.patch` before verifying the result.

The supplemental patch corrects two observed mismatches between the supplied hook script, this 4.14 tree, and current BakaSU main: it moves the post-exec hook onto the successful exec path before `filename` is released, and passes the three arguments expected by `ksu_handle_sys_read`. It runs only after the original script and does not modify any of the three supplied files. CI checks patch applicability before applying it. It is a source correction, not evidence of device runtime validation.

The SUSFS patch includes `fs/susfs.c`, `include/linux/susfs.h`, and `include/linux/susfs_def.h` and reports SUSFS v2.4.0. The hook script declares support for SUSFS 2.3.00 onwards. The SELinux patch removes `static` from specified definitions; it does not add `EXPORT_SYMBOL` declarations for arbitrary external modules.

BakaSU is intentionally selected from `main` as requested. CI records the actual BakaSU commit and the patch commit in build metadata. These inputs must be revalidated when upstream changes. Applying patches successfully does not establish build success or device compatibility.

| Original file | Bytes | SHA-256 |
| --- | ---: | --- |
| `susfs_patch_to_4.14.patch` | 185126 | `4d08ab0c33b997e107568a4f5568c4e4a7f34e4821599695767f22b8e9752138` |
| `selinux_static_export.patch` | 2488 | `8ecbffc11c51749c3250b20ddfafe58b758fee14a2f3403728d98d7d746a8c09` |
| `susfs_inline_hook_patches.sh` | 24509 | `9afa89ee6474b80e2615096b926c1d8eef1cb7585f74130a375fbe6cf63d00f2` |


## bakasu/5.10bpf — 5.10bpf 分支单独适配

The `5.10bpf` branch is still a Linux 4.14.357 tree, but it backports a large set of 5.10 BPF/net/SELinux changes. The CI workflow selects this folder automatically only when the source branch to build is `5.10bpf`; every other branch keeps using `bakasu/4.14/`.

Adaptation notes:

- `susfs_patch_to_5.10bpf.patch` — derived from `bakasu/4.14/susfs_patch_to_4.14.patch`. The `security/selinux/avc.c` hunk is dropped because the 5.10bpf tree already carries it. The `kernel/sys.c` `newuname` hunk is re-based onto the branch's fake-5.10-release `newuname`, and the SUSFS uname spoof runs after that loop so an explicit SUSFS spoof takes precedence.
- `selinux_static_export.patch` — same edits as 4.14, with the `inode_doinit_with_dentry` forward-declaration hunk re-based to the relocated declaration.
- `susfs_inline_hook_patches.sh` — byte-for-byte identical to the 4.14 script.
- `inline-hook-5.10bpf-fix.patch` — byte-for-byte identical to `inline-hook-4.14-fix.patch`, renamed for this folder.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `susfs_patch_to_5.10bpf.patch` | 182554 | `95f2e2eb9f114dbf442c566ac6ae8d566c00e0cbcffa920d012c5f2395794334` |
| `selinux_static_export.patch` | 3259 | `66d9f5fa2103977e0651b0c32972d7b891c3a4a60aff576de181c0a31420b514` |
| `susfs_inline_hook_patches.sh` | 24509 | `9afa89ee6474b80e2615096b926c1d8eef1cb7585f74130a375fbe6cf63d00f2` |
| `inline-hook-5.10bpf-fix.patch` | 1775 | `d5c2d47cfc1ce35003b0400bb1c22efeec9135457052bb4714116620b8a6d687` |
