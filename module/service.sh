#!/system/bin/sh
# Record the boot snapshot, resolve the package blacklist to uids and install
# the netfilter rules (sync.sh does both).

MODDIR=${0%/*}
[ -d "$MODDIR" ] || MODDIR=/data/adb/modules/adbhide
. "$MODDIR/log.sh"

mkdir -p /data/adb/adbhide

# Fallback: if post-fs-data did not load the module, do the insmod here.
# service.sh is known to run and log; keep this path self-contained instead
# of relying on another script with its own environment assumptions.
if [ ! -r /proc/adbhide_kmod ]; then
	KO="$MODDIR/adbhide_kmod.ko"
	adb_log service "kmod not loaded at service stage, loading fallback ($KO)"
	if [ ! -f "$KO" ]; then
		adb_log service "fallback: ko missing $KO"
	else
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
		if [ -f "$MODDIR/port.sh" ]; then
			. "$MODDIR/port.sh" 2>/dev/null
			_p=$(adbhide_detect_port 2>/dev/null)
		fi
		case "$_p" in ''|*[!0-9]*) _p=5555;; esac
		REQ="$REQ adb_port=$_p"
		adb_log service "fallback insmod with: $REQ"
		_out=/data/adb/adbhide/.service-insmod.log
		if [ -x /data/adb/ksud ]; then
			/data/adb/ksud insmod "$KO" $REQ >"$_out" 2>&1
			_rc=$?
			while IFS= read -r _l; do adb_log service "fallback: $_l"; done <"$_out"
			adb_log service "fallback ksud insmod rc=$_rc"
			rm -f "$_out"
		else
			_rc=1
			adb_log service "fallback: /data/adb/ksud not executable"
		fi
		if [ "$_rc" != 0 ]; then
			insmod "$KO" $REQ >"$_out" 2>&1
			_rc=$?
			while IFS= read -r _l; do adb_log service "fallback: $_l"; done <"$_out"
			adb_log service "fallback insmod rc=$_rc"
			rm -f "$_out"
		fi
	fi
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
