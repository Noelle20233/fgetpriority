# Test record

Date: 2026-12-02

## Environment

- Host: Windows 10, Git Bash + WSL Ubuntu.
- Kernel build: DDK `android16-6.12` tree, clang `r536225`, kern `6.12.76-4k`, with
  `CONFIG_MODVERSIONS=y`, `CONFIG_KALLSYMS_ALL=y`, `CONFIG_KPROBES=y`,
  `CONFIG_CFI_CLANG=y`, `CONFIG_SHADOW_CALL_STACK=y`.
- Device kernel: `6.12.69-android16-6-g43b5ab7e247d-abogki561813157-4k`.
- The host still has no adb connection; the device evidence below was provided
  from the target shell.

## Device load evidence

The v0.1.0 ZIP (6.12.76-4k ko) was installed on the 6.12.69 device and loaded:

```text
fgetpriority 28672 0 - Live 0x0000000000000000 (O)
abi=1
hook=raw
rules=0
wildcards=0
generation=2
last_error=0
vermagic=6.12.76-4k
```

Kernel 6.12 `same_magic()` ignores the release token when the module carries
`__versions` CRCs, so the 6.12.76 release string was accepted; the flags and
imported symbol CRCs matched. The raw hook is armed. Rules and Duck Detector
remain to be tested; the installed module had no rule set.

## Host results

- Kernel module builds successfully for `android16-6.12`; vermagic
  `6.12.76-4k SMP preempt mod_unload modversions aarch64`.
- All undefined symbols resolve through the DDK `Module.symvers`; modpost and
  BTF generation pass.
- `tests/run_host_tests.sh`:
  - `test_match: ok` (identity, app range, wildcard, self, dedupe, empty,
    4096 limit).
  - `test_parse: ok` (empty, comments, wildcard, duplicates, invalid range,
    self pair, trailing token).
  - `test_abi: ok` (pair/header sizes and ioctl command size fields).
  - `test_hma: ok` (extra list, template, preset cache, whitelist/opposite,
    critical/system skips, missing config, status).
- `sync-tool` fixture: `com.caller` (10123) hiding `com.target` (10124)
  produced `10123 10124` in `lkm-rules`; an empty HMA scope produced a 0-byte
  `lkm-rules` (which `fgpctl --load` maps to CLEAR_RULES).
- `control.sh` `validate_lkm_rules`: valid pair/wildcard/empty accepted;
  4-digit caller, self pair and trailing token rejected.
- `fgpctl` cross-compiles as a static AArch64 Android 33 ELF with NDK r27c.
- WebUI backend with a fake `fgpctl`/status: status JSON, manual set, contract
  load and clear all pass; `source` switches between `manual` and `contract`.
  Device-side WebUI rendering is not yet exercised.

## Device checklist

Run as root on the target. Replace `10123`/`10124` with real app ids.

1. Confirm the kernel accepts the ko:

```sh
uname -r
ksud boot-info current-kmi
grep fgetpriority /proc/modules
cat /proc/fgetpriority/status
```

Expect `hook=raw` or `hook=kprobe`, `rules=0`, `last_error=0` before rules.

2. Load a two-rule table and check status:

```sh
printf '10123 10124\n10125 *\n' > /data/adb/fgetpriority/test.rules
/data/adb/modules/fgetpriority/fgpctl --load /data/adb/fgetpriority/test.rules
cat /proc/fgetpriority/status
```

3. From app caller 10123, `getpriority(PRIO_USER, 10124)` must return
   `ESRCH`; from the same caller, a visible running app not in the table must
   return its real value. Repeat with `setpriority`, `ioprio_get` and
   `ioprio_set`; all four entries use the same pair table.

4. Send an invalid file (`9999 10124`) and verify the status `rules` and
   `generation` do not change.

5. Open Duck Detector before and after enabling the rules. Record absence of
   `NEW_LISTENER EBUSY` and of the "getpriority notification missing" check.
   This module installs no seccomp filter or listener.

6. Install/uninstall a target app so its app id changes; let the
   `cq_uid_seccomp` watcher resync. Verify the old app id is not hidden and
   the new pair is applied.

7. Remove the module:

```sh
rmmod fgetpriority
```

Then confirm `getpriority` returns the real value and a second reboot has no
bootloop. Next-boot disable marker: `/data/adb/fgetpriority/disable_load`.

## Known unverified points

- 6.12.76 is the only built vermagic here. A `6.12.38-...` or other vendor
  6.12 kernel needs a build against that kernel's source; the kernel will
  reject a different vermagic.
- Device-specific SELinux access to `/dev/fgetpriority`.
- Raw text-patch conflicts if another module (for example `hma_uidfake`) is
  loaded at the same time. Use only one `find_user` hook provider.
- Isolated-process identity mapping must be checked on the target.
- Duck Detector result is not claimed until step 5 is run on a device.