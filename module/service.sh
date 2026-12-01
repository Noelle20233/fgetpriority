#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/load.sh"

mkdir -p "$FGP_STORE" 2>/dev/null
chmod 700 "$FGP_STORE" 2>/dev/null

if [ -e "$FGP_STORE/disable_load" ]; then
	fgp_log "service: disabled by marker, watcher not started"
	exit 0
fi

# post-fs-data normally did this already; repeat in case the kernel was not
# ready for module loading that early.
if [ "$(fgp_source_mode)" = hma ] && [ -x "$FGP_HMA" ]; then
	fgp_hma_sync || fgp_log "service: HMA expansion failed"
fi
fgp_load
fgp_apply

if [ -x "$MODDIR/watcher.sh" ]; then
	sh "$MODDIR/watcher.sh" >>"$FGP_STORE/watch.log" 2>&1 &
fi
if [ -x "$MODDIR/hma-watch.sh" ]; then
	sh "$MODDIR/hma-watch.sh" >>"$FGP_STORE/hma-watch.log" 2>&1 &
fi