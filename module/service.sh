#!/system/bin/sh
# Record the boot snapshot, resolve the package blacklist to uids and install
# the netfilter rules (sync.sh does both).

MODDIR=${0%/*}
[ -d "$MODDIR" ] || MODDIR=/data/adb/modules/adbhide
. "$MODDIR/log.sh"

mkdir -p /data/adb/adbhide

PENDING=/data/adb/adbhide/kmod_pending
TMP_PENDING=/dev/.adbhide_kmod_pending
INITRC_READY=/dev/.adbhide_initrc_ready
SAFETY=/data/adb/adbhide/safety_disable
BANNER=/data/system/adbhide.safety
_SAFETY_BOOT=0
if [ -f "$PENDING" ]; then
	_pver=$(sed -n 's/^version=//p' "$PENDING" | head -1)
	if [ -f "$TMP_PENDING" ]; then
		adb_log service "safety: soft reboot marker, not a crash"
	elif [ -f "$INITRC_READY" ]; then
		_SAFETY_BOOT=1
		adb_log service "safety: unclean shutdown marker found (prev=$_pver), disabling module for this boot"
	else
		adb_log service "safety: initrc hook not active yet, ignoring old marker"
	fi
fi

if [ "$_SAFETY_BOOT" = 1 ]; then
	rm -f "$PENDING" "$TMP_PENDING"
	mkdir -p /data/system
	rmmod adbhide_kmod 2>/dev/null || /data/adb/ksu/bin/busybox rmmod adbhide_kmod 2>/dev/null
	{
		echo "suspected kernel module crash"
		echo "previous_version=$_pver"
		echo "time=$(date '+%Y-%m-%d %H:%M:%S')"
	} >"$SAFETY"
	cp -f "$SAFETY" "$BANNER"
	chmod 644 "$SAFETY" "$BANNER" 2>/dev/null
	adb_log service "safety: crash suspected; kernel module not loaded, native disabled, LSP disabled"
	adb_log service "boot snapshot: safety boot, kernel module skipped"
	exit 0
fi

rm -f "$SAFETY" "$BANNER" "$PENDING" "$TMP_PENDING"

# (Re)load the kernel module at the services stage. This also runs after a
# KernelSU soft reboot, where the old instance is still loaded in the kernel;
# unload it first so the new one can be installed.
KO="$MODDIR/adbhide_kmod.ko"
adb_log service "kmod reload ($KO)"
if [ ! -f "$KO" ]; then
	adb_log service "kmod: ko missing $KO"
else
	if [ -f "$INITRC_READY" ]; then
		printf 'version=%s\ntime=%s\n' "$(sed -n 's/^version=//p' "$MODDIR/module.prop" 2>/dev/null | head -1)" "$(date '+%Y-%m-%d %H:%M:%S')" >"$PENDING"
	fi
	if rmmod adbhide_kmod 2>/dev/null; then
		adb_log service "kmod: rmmod ok"
	elif [ -x /data/adb/ksu/bin/busybox ] && /data/adb/ksu/bin/busybox rmmod adbhide_kmod 2>/dev/null; then
		adb_log service "kmod: rmmod ok (busybox)"
	else
		adb_log service "kmod: rmmod skipped (not loaded)"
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
	if [ -f "$MODDIR/port.sh" ]; then
		. "$MODDIR/port.sh" 2>/dev/null
		_p=$(adbhide_detect_port 2>/dev/null)
	fi
	case "$_p" in ''|*[!0-9]*) _p=5555;; esac
	REQ="$REQ adb_port=$_p"
	adb_log service "kmod: insmod with: $REQ"
	_out=/data/adb/adbhide/.service-insmod.log
	if [ -x /data/adb/ksud ]; then
		/data/adb/ksud insmod "$KO" $REQ >"$_out" 2>&1
		_rc=$?
		while IFS= read -r _l; do adb_log service "kmod: $_l"; done <"$_out"
		adb_log service "kmod: ksud insmod rc=$_rc"
		rm -f "$_out"
	else
		_rc=1
		adb_log service "kmod: /data/adb/ksud not executable"
	fi
	if [ "$_rc" != 0 ]; then
		insmod "$KO" $REQ >"$_out" 2>&1
		_rc=$?
		while IFS= read -r _l; do adb_log service "kmod: $_l"; done <"$_out"
		adb_log service "kmod: insmod rc=$_rc"
		rm -f "$_out"
	fi
	if [ "$_rc" != 0 ] || [ ! -r /proc/adbhide_kmod ]; then
		rm -f "$PENDING" "$TMP_PENDING"
		adb_log service "kmod: load failed, pending marker cleared"
	else
		: >"$TMP_PENDING"
		adb_log service "safety: kmod loaded, boot marker active"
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
        if [ -f "$MODDIR/disable" ] || [ -f "$MODDIR/remove" ]; then
            rm -f "$PENDING"
        fi
        sleep 30
    done
) &
