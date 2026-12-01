#!/system/bin/sh
# Regenerate hma.rules while the selected source is HMA-OSS.
MODDIR=${0%/*}
. "$MODDIR/load.sh"

PIDFILE="$FGP_STORE/hma-watch.pid"
if [ -f "$PIDFILE" ]; then
	previous=$(cat "$PIDFILE" 2>/dev/null || true)
	if [ -n "$previous" ] && kill -0 "$previous" 2>/dev/null; then
		exit 0
	fi
fi
printf '%s\n' "$$" >"$PIDFILE" 2>/dev/null || true
trap 'rm -f "$PIDFILE"' EXIT INT TERM HUP

count=0
while [ "$(getprop sys.boot_completed 2>/dev/null | tr -d '\r')" != 1 ] &&
      [ "$count" -lt 120 ]; do
	sleep 5
	count=$((count + 1))
done

last=
while [ -d "$MODDIR" ]; do
	if [ -e "$FGP_STORE/disable_load" ]; then
		fgp_log "hma-watch: disabled by marker"
		break
	fi
	if [ "$(fgp_source_mode)" != hma ]; then
		last=
		sleep 30
		continue
	fi

	config=$(fgp_find_hma_config)
	if [ -z "$config" ]; then
		last=
		sleep 30
		continue
	fi
	dir=${config%/*}
	preset="$dir/preset_cache_v2.json"
	[ -f "$preset" ] || preset="$dir/preset_cache.json"

	signature=$(stat -c '%n:%Y:%s' "$config" "$preset" /data/system/packages.list 2>/dev/null || true)
	signature=$(printf '%s' "$signature" | tr '\n' ';')
	if [ "$signature" != "$last" ] || [ ! -f "$FGP_HMA_RULES" ]; then
		if fgp_hma_sync --config "$config" --preset-cache "$preset"; then
			fgp_log "hma-watch: expanded $config"
			if fgp_loaded; then
				fgp_apply
			fi
			last=$signature
		fi
	fi
	sleep 30
done