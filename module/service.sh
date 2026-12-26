#!/system/bin/sh
# Record the boot snapshot, resolve the package blacklist to uids and install
# the netfilter rules (sync.sh does both).

MODDIR=${0%/*}
[ -d "$MODDIR" ] || MODDIR=/data/adb/modules/adbhide
. "$MODDIR/log.sh"

mkdir -p /data/adb/adbhide

# Fallback: if post-fs-data's insmod was skipped or failed, retry once the
# services stage is reached (ksud insmod is available here too).
if [ ! -r /proc/adbhide_kmod ]; then
	adb_log service "kmod not loaded at service stage, retrying post-fs-data"
	sh "$MODDIR/post-fs-data.sh"
fi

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
