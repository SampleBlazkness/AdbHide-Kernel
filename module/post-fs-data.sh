#!/system/bin/sh
# Load adbhide_kmod.ko as early as KernelSU allows.
# ksud insmod gives the module kallsyms access; plain insmod is the fallback.

MODDIR=${0%/*}
[ -d "$MODDIR" ] || MODDIR=/data/adb/modules/adbhide
KO="$MODDIR/adbhide_kmod.ko"
. "$MODDIR/log.sh"

mkdir -p /data/adb/adbhide

[ -f "$KO" ] || {
    adb_log kmod "ko missing: $KO"
    exit 0
}

mk_req() {
    # build "target_uids=1,2,3" from the uid file; the kernel never reads files
    _f=/data/adb/adbhide/uids.txt
    _fb=/data/adb/adbhide/uids.last
    _list=""
    for _src in "$_f" "$_fb"; do
        [ -r "$_src" ] || continue
        while read -r _u; do
            case "$_u" in ''|*[!0-9]*) continue;; esac
            _list="${_list:+$_list,}$_u"
        done <"$_src"
        [ -n "$_list" ] && break
        adb_log kmod "uid list empty in $_src"
    done
    [ -n "$_list" ] || { adb_log kmod "no usable uid list"; return 1; }
    echo "target_uids=$_list"
}

REQ="redirect=1 $(mk_req)"
# hdbd on Huawei/Honor, tls.port for wireless debugging; see port.sh.
. "$MODDIR/port.sh" 2>/dev/null
_p=$(adbhide_detect_port 2>/dev/null)
case "$_p" in ''|*[!0-9]*) _p=5555;; esac
REQ="$REQ adb_port=$_p"
adb_log kmod "loading $KO with: $REQ"

_out=/data/adb/adbhide/.insmod.log
if [ -x /data/adb/ksud ]; then
    /data/adb/ksud insmod "$KO" $REQ >"$_out" 2>&1
    _rc=$?
    while IFS= read -r _l; do adb_log kmod "$_l"; done <"$_out"
    adb_log kmod "ksud insmod rc=$_rc"
    rm -f "$_out"
    [ "$_rc" = 0 ] && exit 0
fi

insmod "$KO" $REQ >"$_out" 2>&1
_rc=$?
while IFS= read -r _l; do adb_log kmod "$_l"; done <"$_out"
adb_log kmod "insmod rc=$_rc"
rm -f "$_out"
