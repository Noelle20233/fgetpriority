#!/system/bin/sh
MODDIR=${0%/*}
. "$MODDIR/load.sh"

mkdir -p "$FGP_STORE" 2>/dev/null
chmod 700 "$FGP_STORE" 2>/dev/null

# Load before zygote starts app processes, then push the last known per-target
# table. Package databases are not needed here: the contract already contains
# app ids.
fgp_load
fgp_apply

exit 0