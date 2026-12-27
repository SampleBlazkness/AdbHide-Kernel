#!/system/bin/sh
# KernelSU installer hook: pick the .ko that matches the running kernel.
#
# The module ships one build per KMI; only the matching one is copied to
# $MODPATH/adbhide_kmod.ko, the rest is dropped so the installed tree stays
# small and there is no way to insmod the wrong one by accident.

KREL=$(uname -r)
AND=$(printf '%s' "$KREL" | sed -n 's/.*-android\([0-9][0-9]*\)-.*/\1/p')
VER=$(printf '%s' "$KREL" | sed -n 's/^\([0-9][0-9]*\.[0-9][0-9]*\).*/\1/p')

KMI=
[ -n "$AND" ] && [ -n "$VER" ] && KMI="android${AND}-${VER}"
SRC="$MODPATH/kmi/$KMI/adbhide_kmod.ko"

if [ -z "$KMI" ] || [ ! -f "$SRC" ]; then
    ui_print "! kernel: $KREL"
    ui_print "! supported KMI: $(ls "$MODPATH/kmi" 2>/dev/null | tr '\n' ' ')"
    abort "! no kernel module matches this kernel, installation aborted"
fi

ui_print "- kernel $KREL -> $KMI"
cp -f "$SRC" "$MODPATH/adbhide_kmod.ko" || abort "! cannot copy the kernel module"
rm -rf "$MODPATH/kmi"

# Superseded by this merged module; they must not stay enabled next to it.
rm -rf /data/adb/modules/adbhide_kmod /data/adb/modules/adbhide_native

set_perm "$MODPATH/adbhide_kmod.ko" 0 0 0644
for f in log.sh service.sh sync.sh rules.sh port.sh uninstall.sh; do
    [ -f "$MODPATH/$f" ] && set_perm "$MODPATH/$f" 0 0 0755
done
set_perm "$MODPATH/zygisk/arm64-v8a.so" 0 0 0644
chmod 0755 "$MODPATH"/*.sh 2>/dev/null

# Hot reload: replace the running kmod immediately, no reboot / soft reboot needed.
hot_log() {
    printf '%s [update] %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >> /data/adb/adbhide/adbhide.log 2>/dev/null
}
mkdir -p /data/adb/adbhide
rm -f /data/adb/adbhide/safety_disable /data/system/adbhide.safety
hot_log "installing $(grep '^version=' "$MODPATH/module.prop" 2>/dev/null | head -1)"
if [ -f "$MODPATH/adbhide_kmod.ko" ]; then
    printf 'boot_id=%s\nversion=%s\ntime=%s\n' "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)" "$(grep '^version=' "$MODPATH/module.prop" 2>/dev/null | head -1 | cut -d= -f2-)" "$(date '+%Y-%m-%d %H:%M:%S')" > /data/adb/adbhide/kmod_pending
    if rmmod adbhide_kmod 2>/dev/null; then
        hot_log "rmmod ok"
    elif [ -x /data/adb/ksu/bin/busybox ] && /data/adb/ksu/bin/busybox rmmod adbhide_kmod 2>/dev/null; then
        hot_log "rmmod ok (busybox)"
    else
        hot_log "rmmod skipped (not loaded)"
    fi
    _list=""
    for _src in /data/adb/adbhide/uids.txt /data/adb/adbhide/uids.last; do
        [ -r "$_src" ] || continue
        while read -r _u; do
            case "$_u" in ''|*[!0-9]*) continue;; esac
            _list="${_list:+$_list,}$_u"
        done <"$_src"
        [ -n "$_list" ] && break
    done
    REQ="redirect=1"
    [ -n "$_list" ] && REQ="$REQ target_uids=$_list"
    _p=$(getprop service.adb.tcp.port 2>/dev/null)
    case "$_p" in ''|*[!0-9]*) _p=$(getprop service.adb.tls.port 2>/dev/null);; esac
    case "$_p" in ''|*[!0-9]*) _p=5555;; esac
    REQ="$REQ adb_port=$_p"
    hot_log "insmod with: $REQ"
    _out=/data/adb/adbhide/.update-insmod.log
    _rc=1
    if [ -x /data/adb/ksud ]; then
        /data/adb/ksud insmod "$MODPATH/adbhide_kmod.ko" $REQ >"$_out" 2>&1
        _rc=$?
        while IFS= read -r _l; do hot_log "$_l"; done <"$_out"
        hot_log "ksud insmod rc=$_rc"
        rm -f "$_out"
    fi
    if [ "$_rc" != 0 ]; then
        insmod "$MODPATH/adbhide_kmod.ko" $REQ >"$_out" 2>&1
        _rc=$?
        while IFS= read -r _l; do hot_log "$_l"; done <"$_out"
        hot_log "insmod rc=$_rc"
        rm -f "$_out"
    fi
    if [ "$_rc" = 0 ]; then
        MODULE_HOT_INSTALL_REQUEST=true
        ui_print "NO REBOOT REQUIRED."
    else
        rm -f /data/adb/adbhide/kmod_pending
        ui_print "KERNEL MODULE LOAD FAILED. PLEASE CONTACT THE MODULE AUTHOR."
    fi
else
    rm -f /data/adb/adbhide/kmod_pending
    ui_print "KERNEL MODULE LOAD FAILED. PLEASE CONTACT THE MODULE AUTHOR."
fi
