#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/load.sh"

PIDFILE="$FGP_STORE/watcher.pid"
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
missing=0
while [ -d "$MODDIR" ]; do
	if [ -e "$FGP_STORE/disable_load" ]; then
		fgp_log "watcher: disabled by marker"
		break
	fi

	mode=$(fgp_source_mode)
	if [ "$mode" = manual ]; then
		if [ -f "$FGP_STORE/rules" ]; then
			target="$FGP_STORE/rules"
		else
			target=
		fi
	elif [ "$mode" = hma ]; then
		if [ -f "$FGP_HMA_RULES" ]; then
			target="$FGP_HMA_RULES"
		else
			target=
		fi
	elif [ -f "$FGP_CONTRACT" ]; then
		target="$FGP_CONTRACT"
	else
		target=
	fi

	if [ -n "$target" ]; then
		missing=0
		if ! fgp_loaded; then
			fgp_load && last=
		fi
		signature=$(stat -c '%n:%Y:%s' "$target" 2>/dev/null)
		if [ "$signature" != "$last" ]; then
			if fgp_apply; then
				last=$signature
			fi
		fi
	elif [ "$mode" = manual ]; then
		# Manual mode with no rules file means "hide nothing"; clear once.
		if [ "$last" != "manual-empty" ]; then
			if fgp_loaded && [ -x "$FGP_CTL" ]; then
				"$FGP_CTL" --clear --device "$FGP_DEVICE" >>"$FGP_LOG" 2>&1
				fgp_log "watcher: manual mode has no rules, cleared"
			fi
			last=manual-empty
		fi
	elif [ "$mode" = hma ]; then
		# No expansion yet; hma-watch.sh will create it after boot.
		if [ "$last" != "hma-empty" ]; then
			if fgp_loaded && [ -x "$FGP_CTL" ]; then
				"$FGP_CTL" --clear --device "$FGP_DEVICE" >>"$FGP_LOG" 2>&1
				fgp_log "watcher: no HMA expansion yet, cleared"
			fi
			last=hma-empty
		fi
	else
		missing=$((missing + 1))
		producer_gone=0
		[ -d /data/adb/modules/cq_uid_seccomp ] || producer_gone=1
		[ -f /data/adb/modules/cq_uid_seccomp/disable ] && producer_gone=1
		# The producer is absent/disabled (clear on the first poll), or it has
		# not produced a contract for 60s. Do not keep hiding stale app ids.
		if [ -f "$FGP_STORE/rules" ] &&
		   { [ "$missing" -ge 3 ] || [ "$producer_gone" = 1 ]; }; then
			rm -f "$FGP_STORE/rules"
			if fgp_loaded && [ -x "$FGP_CTL" ]; then
				"$FGP_CTL" --clear --device "$FGP_DEVICE" >>"$FGP_LOG" 2>&1
				fgp_log "watcher: contract missing, cleared stale rules"
			fi
			last=
		fi
	fi
	sleep 20
done