#!/system/bin/sh
# Shared logging for AdbHide module scripts. One file, appended by short-lived
# scripts; no background drainer, so it stays cheap on battery.

ADBHIDE_LOGDIR=/data/adb/adbhide
ADBHIDE_LOG=$ADBHIDE_LOGDIR/adbhide.log
[ -d "$ADBHIDE_LOGDIR" ] || mkdir -p "$ADBHIDE_LOGDIR" 2>/dev/null

adb_log() {
    _t="$1"; shift
    printf '%s [%s] %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$_t" "$*" >>"$ADBHIDE_LOG" 2>/dev/null
}

# Log the kernel state snapshot (skip the event ring; events are collected by
# the manager on export, so no always-on polling is needed).
adb_log_kernel() {
    _t="$1"
    if [ -r /proc/adbhide_kmod ]; then
        while IFS= read -r _l; do
            case "$_l" in
                "  ev "*) continue ;;
            esac
            adb_log "$_t" "$_l"
        done < /proc/adbhide_kmod
    else
        adb_log "$_t" "kernel: /proc/adbhide_kmod not present (module not loaded)"
    fi
    if [ -r /proc/adbhide_uids ]; then
        _eff=$(tr '\n' ',' < /proc/adbhide_uids | sed 's/,$//')
        adb_log "$_t" "effective_uids=[$_eff]"
    fi
}

# Rotate once the log exceeds 2 MB (old copy kept as adbhide.log.old).
_adb_rotate() {
    if [ -f "$ADBHIDE_LOG" ]; then
        _sz=$(wc -c <"$ADBHIDE_LOG" 2>/dev/null)
        case "$_sz" in
            ''|*[!0-9]*) _sz=0 ;;
        esac
        if [ "$_sz" -gt 2097152 ]; then
            mv -f "$ADBHIDE_LOG" "$ADBHIDE_LOG.old" 2>/dev/null
        fi
    fi
}
_adb_rotate
