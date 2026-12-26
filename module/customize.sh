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
for f in log.sh post-fs-data.sh service.sh sync.sh rules.sh port.sh uninstall.sh; do
    [ -f "$MODPATH/$f" ] && set_perm "$MODPATH/$f" 0 0 0755
done
set_perm "$MODPATH/zygisk/arm64-v8a.so" 0 0 0644
chmod 0755 "$MODPATH"/*.sh 2>/dev/null
