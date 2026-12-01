# fgetpriority

Per-caller `getpriority` / `setpriority` / `ioprio_get` / `ioprio_set` hiding as
an arm64 LKM. A rule is a `(callerAppId, targetAppId)` pair; `*` means "this
caller hides every other ordinary app in its Android user". Applications not
named as callers keep the real syscall results. An empty table hides nothing.

This fork adds:

- an RCU-published, per-caller rule table (no global all-app hiding);
- a misc device `/dev/fgetpriority` with `SET_RULES`, `CLEAR_RULES`,
  `GET_STATUS`;
- `/proc/fgetpriority/status` diagnostics;
- the static helper `fgpctl` and boot/watch scripts;
- a pure-text contract with `cq_uid_seccomp`:
  `/data/adb/cq_uid_seccomp/lkm-rules`.

It does **not** install seccomp filters or a seccomp listener. Rules are applied
inside `find_user()` via the existing raw-branch hook, with the kprobe path as
fallback.

## Install

1. Build or obtain `fgetpriority_v0.1.1.zip` for your KMI.
2. Install it with KernelSU Next and reboot.
3. Check:

```sh
su -c 'grep fgetpriority /proc/modules'
su -c 'cat /proc/fgetpriority/status'
```

The kernel only admits a matching vermagic/CRC. This repository's build output
is `android16-6.12` against `6.12.76-4k`; a vendor `6.12.x` kernel may need its
own build.

With `CONFIG_MODVERSIONS`, the kernel ignores the vermagic release token when
the module has CRCs and compares only the flags plus symbol CRCs. The
`6.12.76-4k` ko was observed loading on
`6.12.69-android16-6-g43b5ab7e247d-abogki561813157-4k` with `hook=raw`; rules
and Duck Detector are still pending. See [docs/TEST-RESULTS.md](docs/TEST-RESULTS.md).

## Rules

See [docs/FGP-RULES.md](docs/FGP-RULES.md). Minimal manual use:

```sh
su -c 'printf "10123 10124\n10123 *\n" > /data/adb/fgetpriority/manual.rules'
su -c '/data/adb/modules/fgetpriority/fgpctl --load /data/adb/fgetpriority/manual.rules'
su -c '/data/adb/modules/fgetpriority/fgpctl --status'
su -c '/data/adb/modules/fgetpriority/fgpctl --clear'
```

When the module is installed, prefer the HMA-OSS contract file. `cq_uid_seccomp`
writes `/data/adb/cq_uid_seccomp/lkm-rules` after expanding its HMA rules; this
module's watcher pushes it. Only app ids travel through the file.

## WebUI

Open the module's WebUI in KernelSU Next. It shows the loaded state, hook mode,
rule/wildcard counts, generation, last error and vermagic, and provides:

- a textarea for `callerAppId targetAppId` rules;
- **应用手动规则** — applies the textarea and switches the source to manual;
- **从 HMA 契约加载** — loads `/data/adb/cq_uid_seccomp/lkm-rules` and switches
  the source to that contract;
- **清空** — clears the kernel table (manual empty source);
- **重新加载 LKM** — retries loading the module and applying the selected source.

The selected source is stored in `/data/adb/fgetpriority/source` (`manual` or
`contract`), so a later HMA sync does not silently overwrite manual rules.
If the page says "未加载", check `/data/adb/fgetpriority/load.log` and dmesg.
The WebUI backend is `module/webui.sh`; it uses the same `fgpctl` rules
validation and never replaces a valid table with an invalid one.

## Boot and updates

- `post-fs-data.sh` loads the LKM and applies the last known rules before apps
  start. It does not need `pm` or the package database.
- `service.sh` retries the load, applies again and starts `watcher.sh`.
- The watcher polls the contract every 20 seconds and reapplies on change.
- A failed load or a bad rule file never changes the previous kernel table.
- If the contract is absent and `cq_uid_seccomp` is absent/disabled, the
  persisted table is cleared on the first watcher poll; otherwise it waits 60
  seconds for the producer to create the contract.

## Disable and rollback

Next-boot autoload disable:

```sh
su -c 'touch /data/adb/fgetpriority/disable_load'
su -c 'reboot'
```

The marker stops both loading and applying. It does **not** unload a module that
is already active. To restore immediately:

```sh
su -c 'rmmod fgetpriority'
```

`uninstall.sh` also calls `rmmod` and stops the watcher. Keep a boot/recovery
path: a wrong-KMI module can hang or crash the kernel even though the scripts
never force-load one.

## Build

Kernel module, using the DDK tree for your KMI:

```sh
export PATH=/opt/ddk/clang/clang-r536225/bin:$PATH
export ARCH=arm64 LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-
make -C /opt/ddk/kdir/android16-6.12 M=$PWD/kernel CONFIG_FGETPRIORITY=m modules
```

`pahole` (dwarves) must be on `PATH` for `CONFIG_DEBUG_INFO_BTF_MODULES`.
`kernel/build_ddk.sh` builds all KMIs inside the DDK containers.

Static helper:

```sh
python tools/fgpctl/build.py --ndk /path/to/android-ndk
```

Host tests:

```sh
sh tests/run_host_tests.sh
```

Current host/build results and the device checklist are in
[docs/TEST-RESULTS.md](docs/TEST-RESULTS.md). No device was attached during
this build, so Duck Detector results still need to be recorded on the target.

Packaging (expects `module/ko/<kmi>_arm64_fgetpriority.ko` and
`module/fgpctl`):

```sh
python tools/package_module.py --kmi android16-6.12
```

## GitHub Actions: exact 6.12.69

The workflow [.github/workflows/build-6.12.69.yml](.github/workflows/build-6.12.69.yml)
builds a ko for a `6.12.69-android16-6` kernel without a local toolchain:

- fetches `android16-6.12.69_r00` from `android.googlesource.com`;
- starts from the DDK `android16-6.12` GKI config, sets
  `CONFIG_LOCALVERSION="-android16-6"`, and disables `LOCALVERSION_AUTO`;
- keeps `GENDWARFKSYMS` + DWARF (required for matching GKI symbol CRCs),
  MODVERSIONS, CFI and shadow call stack; disables KASAN, Rust, BTF and WERROR
  only to reduce build size/time;
- builds `vmlinux`, reuses `vmlinux.symvers` as `Module.symvers` when no module
  tree was built, then builds the fgetpriority module against that tree;
- rejects the artifact unless its vermagic starts with
  `6.12.69-android16-6`;
- builds `fgpctl` and uploads a tagged ZIP artifact.

Run it from **Actions → Build 6.12.69 (android16-6) → Run workflow**. Inputs:

- `localversion`: default `-android16-6`; use `-android16-6-4k` if your
  `uname -r` contains it.
- `source_tag`: default `android16-6.12.69_r00`.

The DDK config is a GKI-compatible base. For absolute CRC certainty, use the
device's `/proc/config.gz` as the starting `.config` (replace the copy step).
The workflow builds with `GENDWARFKSYMS` because plain genksyms produces
different CRCs even on the same source tag.

## Licensing

Kernel module, `fgpctl`, headers and tests are GPL-2.0-only. Do not copy
Apache-2.0 module-one source or AGPL-3.0 HMA-OSS preset data into this tree.
The only integration is the plain app-id text file described above.

## Credits

- [backslashxx](https://github.com/backslashxx) - initial project owner
- [KodateMitsuru](https://github.com/KodateMitsuru) - LKM installation script and other indirect contributions