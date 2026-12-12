#!/system/bin/sh
# The kernel module stays loaded until the next reboot; the property marker
# written by older releases is the only file outside /data/adb this module
# touched, so it is removed here.

rm -f /data/system/adbhide.hook
echo "$(date) module removed (reboot to unload)" >>/data/adb/adbhide/kmod.log 2>/dev/null
