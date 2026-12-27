#!/system/bin/sh
# The kernel module stays loaded until the next boot; the property marker
# written by older releases is the only file outside /data/adb this module
# touched, so it is removed here.

rm -f /data/system/adbhide.hook /data/system/adbhide.safety
rm -f /data/adb/adbhide/kmod_pending /dev/.adbhide_kmod_pending /data/adb/adbhide/safety_disable
. "${0%/*}/log.sh" 2>/dev/null
adb_log uninstall "module removed"
