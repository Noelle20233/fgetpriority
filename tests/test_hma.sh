#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TOOL=${1:?usage: test_hma.sh TOOL}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

cat >"$TMP/config.json" <<'EOF'
{
  "scope": {
    "com.caller": {"extraAppList": ["com.target"]},
    "com.tmplcaller": {"applyTemplates": ["t1"]},
    "com.wl": {
      "useWhitelist": true,
      "extraAppList": ["com.exempt"],
      "extraOppositeAppList": ["com.target"]
    },
    "com.presetcaller": {"applyPresets": ["detector_apps"]},
    "com.google.android.gms": {"extraAppList": ["com.target"]}
  },
  "templates": {"t1": {"appList": ["com.tmpl"]}},
  "ignoredPackagesForPresets": []
}
EOF

cat >"$TMP/preset_cache_v2.json" <<'EOF'
{"cache": {"detector_apps": ["com.preset"]}, "riskyPackageCache": []}
EOF

cat >"$TMP/packages.list" <<'EOF'
com.caller 10123 0 /data/user/0/com.caller default 3003 1 @null
com.tmplcaller 10130 0 /data/user/0/com.tmplcaller default 3003 1 @null
com.wl 10140 0 /data/user/0/com.wl default 3003 1 @null
com.presetcaller 10150 0 /data/user/0/com.presetcaller default 3003 1 @null
com.google.android.gms 10160 0 /data/user/0/com.google.android.gms default 3003 1 @system
com.target 10124 0 /data/user/0/com.target default 3003 1 @null
com.visible 10125 0 /data/user/0/com.visible default 3003 1 @null
com.tmpl 10131 0 /data/user/0/com.tmpl default 3003 1 @null
com.exempt 10141 0 /data/user/0/com.exempt default 3003 1 @null
com.preset 10151 0 /data/user/0/com.preset default 3003 1 @null
com.android.systemui 10200 0 /data/user/0/com.android.systemui default 3003 1 @system
com.sysapp 10500 0 /data/system/com.sysapp default 3003 1 @system
com.gmsclient 10170 0 /data/user/0/com.gmsclient default 3003 1 @null
EOF

"$TOOL" --config "$TMP/config.json" \
	--preset-cache "$TMP/preset_cache_v2.json" \
	--packages "$TMP/packages.list" \
	--out "$TMP/hma.rules" --report "$TMP/report.json" >/dev/null

must() { grep -qxF "$1" "$TMP/hma.rules" || { echo "missing: $1" >&2; exit 1; }; }
must_not() { if grep -qxF "$1" "$TMP/hma.rules"; then echo "unexpected: $1" >&2; exit 1; fi; }

must "10123 10124"
must_not "10123 10125"
must "10130 10131"
must "10150 10151"
must_not "10160 10124"
must_not "10140 10200"
must_not "10140 10500"
must "10140 10124"
must "10140 10125"
must_not "10140 10141"
grep -q '"ok":true' "$TMP/report.json"
grep -q '"rules":11' "$TMP/report.json"

"$TOOL" --status --config "$TMP/config.json" \
	--preset-cache "$TMP/preset_cache_v2.json" \
	--packages "$TMP/packages.list" | grep -q '"configFound":true'

if "$TOOL" --config "$TMP/missing.json" --packages "$TMP/packages.list" \
	--out "$TMP/none.rules" >/dev/null 2>&1; then
	echo "missing config unexpectedly succeeded" >&2
	exit 1
fi

echo "test_hma: ok"