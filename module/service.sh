#!/system/bin/sh
# Record the boot snapshot, resolve the package blacklist to uids and install
# the netfilter rules (sync.sh does both).

MODDIR=${0%/*}
. "$MODDIR/log.sh"

mkdir -p /data/adb/adbhide

adb_log service "boot snapshot: module scripts started"
adb_log_kernel service

sh "$MODDIR/sync.sh"

# Wireless debugging picks a new random port on every toggle. Re-apply the
# netfilter rules (and the kernel parameter) when it changes so the REJECT
# follows it. hdbd on Huawei/Honor is covered by port.sh. Poll slowly to keep
# wakeups cheap.
. "$MODDIR/port.sh" 2>/dev/null
(
    LAST=""
    while true; do
        if command -v adbhide_detect_port >/dev/null 2>&1; then
            NOW=$(adbhide_detect_port 2>/dev/null)
        else
            NOW=$(ss -ltnp 2>/dev/null | awk '$1 == "LISTEN" && /(adbd|hdbd)/ {
                n = split($4, a, ":"); print a[n]; exit }')
        fi
        case "$NOW" in ''|*[!0-9]*) NOW="" ;; esac
        if [ -n "$NOW" ] && [ "$NOW" != "$LAST" ]; then
            LAST="$NOW"
            adb_log portwatch "adb port changed -> $NOW"
            sh "$MODDIR/rules.sh"
        fi
        sleep 30
    done
) &
