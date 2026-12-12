#!/system/bin/sh
# AdbHide 残留清理 / residue cleanup.
#
# Run as root AFTER the APK and both KSU modules are uninstalled:
#   su -c 'sh /sdcard/Download/adbhide_cleanup.sh'
#
# It writes the package list it found to
#   /sdcard/Download/adbhide_list_backup.txt
# and then removes every file the three parts left behind. The kernel module
# stays loaded until the next reboot; this script only removes its files.

OUT=/sdcard/Download/adbhide_list_backup.txt
CONF=/data/adb/adbhide/blacklist.conf
UIDS=/data/adb/adbhide/uids.txt
TMP=/data/local/tmp/adbhide_list.$$
LOG=/sdcard/Download/adbhide_cleanup.log

say() { echo "$*" | tee -a "$LOG"; }

[ "$(id -u)" = "0" ] || { echo "run as root"; exit 1; }

: >"$TMP"

# 1. Package names as the manager wrote them.
if [ -r "$CONF" ]; then
    sed -e 's/\r$//' -e 's/^package://' -e '/^#/d' -e '/^[[:space:]]*$/d' "$CONF" >>"$TMP"
fi

# 2. If the config is already gone, rebuild names from the uid list so the
#    backup is still useful after a full uninstall.
if [ ! -s "$TMP" ] && [ -r "$UIDS" ]; then
    PM=$(pm list packages -U 2>/dev/null)
    while read -r u; do
        case "$u" in ''|*[!0-9]*) continue;; esac
        echo "$PM" | sed -n "s/^package:\([^ ]*\) uid:.*\b$u\b.*/\1/p" >>"$TMP"
    done <"$UIDS"
fi

sort -u "$TMP" | grep -v '^$' >"$OUT"
rm -f "$TMP"

if [ -s "$OUT" ]; then
    say "backup: $OUT ($(grep -c . "$OUT") packages)"
else
    say "backup: no package list found, $OUT not written"
fi

# 3. Files.
for d in /data/adb/modules/adbhide /data/adb/modules/adbhide_kmod \
         /data/adb/modules/adbhide_native /data/adb/adbhide; do
    [ -e "$d" ] && { rm -rf "$d"; say "removed $d"; }
done
for f in /data/system/adbhide.hook /data/system/adbhide.props; do
    [ -e "$f" ] && { rm -f "$f"; say "removed $f"; }
done
rm -f /data/local/tmp/adbhide*.apk 2>/dev/null
rm -rf /sdcard/Android/data/com.blazkness.adbhide 2>/dev/null

# 4. netfilter chains (the jumps keep them referenced, so delete the jumps
#    first).
for cmd in iptables ip6tables; do
    for chain in ADBHIDE_PORTS ADBHIDE_MDNS_G; do
        while $cmd -D OUTPUT -j "$chain" 2>/dev/null; do :; done
        $cmd -F "$chain" 2>/dev/null
        $cmd -X "$chain" 2>/dev/null
    done
done
say "netfilter chains removed"

# 5. Unload if the kernel allows it; otherwise the reboot does it.
if lsmod 2>/dev/null | grep -q '^adbhide_kmod'; then
    rmmod adbhide_kmod 2>/dev/null && say "kernel module unloaded" \
        || say "kernel module still loaded, reboot to unload"
fi

say "done. Reboot to finish; the package list is in $OUT"
