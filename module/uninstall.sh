#!/system/bin/sh
PATH=/data/adb/ksu/bin:$PATH
STORE=/data/adb/fgetpriority

if [ -f "$STORE/watcher.pid" ]; then
	kill "$(cat "$STORE/watcher.pid" 2>/dev/null)" 2>/dev/null || true
	rm -f "$STORE/watcher.pid"
fi
if [ -f "$STORE/hma-watch.pid" ]; then
	kill "$(cat "$STORE/hma-watch.pid" 2>/dev/null)" 2>/dev/null || true
	rm -f "$STORE/hma-watch.pid"
fi

# getpriority_hook_exit() restores the find_user entry and all four callsites.
if grep -q '^fgetpriority ' /proc/modules 2>/dev/null; then
	rmmod fgetpriority >/dev/null 2>&1 || true
fi

# Keep $STORE/rules and the disable marker so a reinstall starts from the last
# known state instead of silently hiding a stale global set.
exit 0