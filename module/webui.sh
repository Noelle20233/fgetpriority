#!/system/bin/sh
# Small WebUI backend. stdout is one JSON document on success; stderr is shown
# by the page when a command fails.
MODDIR=${0%/*}
. "$MODDIR/load.sh"

mkdir -p "$FGP_STORE" 2>/dev/null
chmod 700 "$FGP_STORE" 2>/dev/null
RULES="$FGP_STORE/rules"
SOURCE="$FGP_STORE/source"
ERR="$FGP_STORE/.webui.err"
STATUS_FILE=${FGP_STATUS:-/proc/fgetpriority/status}

b64_file() {
	if command -v base64 >/dev/null 2>&1; then
		base64 "$1" 2>/dev/null | tr -d '\r\n'
	else
		toybox base64 "$1" 2>/dev/null | tr -d '\r\n'
	fi
}

status_json() {
	hook=none
	rules=0
	wildcards=0
	generation=0
	last_error=0
	vermagic=unknown
	if [ -r "$STATUS_FILE" ]; then
		hook=$(sed -n 's/^hook=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
		rules=$(sed -n 's/^rules=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
		wildcards=$(sed -n 's/^wildcards=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
		generation=$(sed -n 's/^generation=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
		last_error=$(sed -n 's/^last_error=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
		vermagic=$(sed -n 's/^vermagic=//p' "$STATUS_FILE" 2>/dev/null | head -n 1)
	fi
	[ -n "$hook" ] || hook=none
	[ -n "$rules" ] || rules=0
	[ -n "$wildcards" ] || wildcards=0
	[ -n "$generation" ] || generation=0
	[ -n "$last_error" ] || last_error=0
	[ -n "$vermagic" ] || vermagic=unknown

	loaded=false
	fgp_loaded && loaded=true
	contract=false
	[ -f "$FGP_CONTRACT" ] && contract=true
	hma_config=$(fgp_find_hma_config)
	hma=false
	[ -n "$hma_config" ] && hma=true
	source=$(fgp_source_mode)
	text64=
	active_file="$RULES"
	[ "$source" = hma ] && active_file="$FGP_HMA_RULES"
	[ -f "$active_file" ] && text64=$(b64_file "$active_file")

	printf '{"ok":true,"loaded":%s,"hook":"%s","rules":%s,"wildcards":%s,' \
		"$loaded" "$hook" "$rules" "$wildcards"
	printf '"generation":%s,"last_error":%s,"vermagic":"%s",' \
		"$generation" "$last_error" "$vermagic"
	printf '"source":"%s","contract":%s,"contractPath":"%s",' \
		"$source" "$contract" "$FGP_CONTRACT"
	printf '"hmaConfig":%s,"hmaConfigPath":"%s","textB64":"%s"}\n' \
		"$hma" "$hma_config" "$text64"
}

need_loaded() {
	if ! fgp_loaded; then
		echo "fgetpriority is not loaded; check $FGP_LOG and dmesg" >&2
		exit 3
	fi
	if [ ! -x "$FGP_CTL" ]; then
		echo "missing $FGP_CTL" >&2
		exit 3
	fi
	if [ ! -e "$FGP_DEVICE" ]; then
		echo "missing $FGP_DEVICE" >&2
		exit 3
	fi
}

load_encoded() {
	encoded=${1:-}
	[ "${#encoded}" -le 131072 ] || {
		echo "rules text is too large" >&2
		exit 2
	}
	case "$encoded" in
		*[!A-Za-z0-9+/=]*) echo "invalid base64 payload" >&2; exit 2 ;;
	esac
	tmp="$FGP_STORE/.rules.in.$$"
	trap 'rm -f "$tmp" "$ERR"' EXIT
	if command -v base64 >/dev/null 2>&1; then
		printf '%s' "$encoded" | base64 -d >"$tmp" 2>"$ERR" || {
			cat "$ERR" >&2
			exit 4
		}
	else
		printf '%s' "$encoded" | toybox base64 -d >"$tmp" 2>"$ERR" || {
			cat "$ERR" >&2
			exit 4
		}
	fi
	need_loaded

	"$FGP_CTL" --check "$tmp" >/dev/null 2>"$ERR" || {
		cat "$ERR" >&2
		exit 4
	}
	"$FGP_CTL" --load "$tmp" --device "$FGP_DEVICE" >/dev/null 2>"$ERR" || {
		cat "$ERR" >&2
		exit 5
	}
	chmod 600 "$tmp" 2>/dev/null
	mv -f "$tmp" "$RULES"
	printf 'manual\n' >"$SOURCE"
	chmod 600 "$SOURCE" 2>/dev/null
	trap - EXIT
	rm -f "$ERR"
	status_json
}

case "${1:-status}" in
	status)
		status_json
		;;
	set)
		load_encoded "${2:-}"
		;;
	clear)
		if fgp_loaded && [ -x "$FGP_CTL" ] && [ -e "$FGP_DEVICE" ]; then
			"$FGP_CTL" --clear --device "$FGP_DEVICE" >/dev/null 2>"$ERR" || {
				cat "$ERR" >&2
				exit 5
			}
		fi
		: >"$RULES"
		chmod 600 "$RULES" 2>/dev/null
		printf 'manual\n' >"$SOURCE"
		chmod 600 "$SOURCE" 2>/dev/null
		rm -f "$ERR"
		status_json
		;;
	contract)
		[ -f "$FGP_CONTRACT" ] || {
			echo "contract not found: $FGP_CONTRACT" >&2
			exit 2
		}
		need_loaded
		"$FGP_CTL" --load "$FGP_CONTRACT" --device "$FGP_DEVICE" >/dev/null 2>"$ERR" || {
			cat "$ERR" >&2
			exit 5
		}
		cp -f "$FGP_CONTRACT" "$FGP_STORE/.rules.new" 2>/dev/null &&
			chmod 600 "$FGP_STORE/.rules.new" 2>/dev/null &&
			mv -f "$FGP_STORE/.rules.new" "$RULES" 2>/dev/null
		printf 'contract\n' >"$SOURCE"
		chmod 600 "$SOURCE" 2>/dev/null
		rm -f "$ERR"
		status_json
		;;
	hma)
		[ -x "$FGP_HMA" ] || {
			echo "missing $FGP_HMA" >&2
			exit 2
		}
		"$FGP_HMA" --out "$FGP_HMA_RULES" >"$FGP_STORE/.hma.report" 2>"$ERR" || {
			cat "$ERR" >&2
			exit 4
		}
		need_loaded
		"$FGP_CTL" --load "$FGP_HMA_RULES" --device "$FGP_DEVICE" >/dev/null 2>"$ERR" || {
			cat "$ERR" >&2
			exit 5
		}
		printf 'hma\n' >"$SOURCE"
		chmod 600 "$SOURCE" 2>/dev/null
		rm -f "$ERR"
		status_json
		;;
	reload)
		fgp_load || {
			echo "insmod failed; see $FGP_LOG" >&2
			exit 3
		}
		fgp_apply || {
			echo "module loaded but rules were not applied; see $FGP_LOG" >&2
			exit 4
		}
		status_json
		;;
	*)
		echo "usage: webui.sh status|set BASE64|clear|contract|hma|reload" >&2
		exit 2
		;;
esac