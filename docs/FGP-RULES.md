# fgetpriority rule contract

The kernel understands one pair per line:

```
<callerAppId> <targetAppId>
<callerAppId> *
```

- `callerAppId` and `targetAppId` are Android app ids, not full uids: `10000..19999`.
- `*` hides every other ordinary app **in the caller's Android user**.
- `caller == target` is rejected for exact pairs and is never hidden through a wildcard.
- Blank lines and `#` comments are accepted by `fgpctl`.
- Duplicates are removed; at most 4096 pairs are accepted.
- Empty file means **hide nothing**. It never means "hide everything".

Kernel matching:

1. `current_uid()` is the caller; the `find_user()` argument is the target.
2. Isolated ids keep the original fgp user-namespace mapping.
3. Both sides become `(user offset, app id)`; the user offsets must match.
4. Exact `(caller, target)` or `(caller, *)` must be present in the live table.
5. Only `getpriority`, `setpriority`, `ioprio_get` and `ioprio_set` reach
   `find_user()`; their behavior is identical.

## Module one integration

`cq_uid_seccomp`'s `sync-tool` expands its HMA-OSS rules to app ids and writes:

```
/data/adb/cq_uid_seccomp/lkm-rules
```

Only app id pairs cross this file boundary. No HMA-OSS presets, package names
or module-one source is copied into this GPL-2.0-only repository.

The WebUI writes `/data/adb/fgetpriority/source`:

- `manual` — boot and watcher use `/data/adb/fgetpriority/rules`;
- `contract` — use `/data/adb/cq_uid_seccomp/lkm-rules`.

Without a marker, a present contract is used; otherwise manual rules. Applying
the WebUI textarea selects `manual`, while **从 HMA 契约加载** selects
`contract` and copies the contract to the persisted rules file.

`fgetpriority` applies that file from `post-fs-data.sh` before apps start. Its
watcher reapplies it when the file changes. If the contract is missing at boot,
the last successful table in `/data/adb/fgetpriority/rules` is used; if the
producer module is absent/disabled the table is cleared on the first poll, and
otherwise after three polls (60s) with no contract.

## fgpctl

```
fgpctl --load <file> [--device /dev/fgetpriority]
fgpctl --clear       [--device /dev/fgetpriority]
fgpctl --status      [--device /dev/fgetpriority]
fgpctl --check <file>
```

`--load` and `--clear` print a JSON status after the operation. A parse error or
ioctl failure leaves the previously published kernel table untouched.

Kernel status is also available at `/proc/fgetpriority/status`:

```
abi=1
hook=raw
rules=12
wildcards=1
generation=7
last_error=0
vermagic=6.12.76-4k SMP preempt mod_unload modversions aarch64
```