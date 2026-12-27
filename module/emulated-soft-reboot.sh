#!/system/bin/sh
# KernelSU soft reboot does not run init's shutdown trigger, so clear the boot
# marker here. service.sh will write it again after reloading the kmod.
rm -f /data/adb/adbhide/kmod_pending
