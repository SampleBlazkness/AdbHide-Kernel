#!/system/bin/sh
# blacklist.conf (package names) -> uids.txt -> live kernel list -> netfilter.
#
# Run at boot by service.sh and on demand from the app's "sync" button, so a
# newly installed app is covered without a reboot.

MODDIR=${0%/*}
. "$MODDIR/log.sh"
[ -f /data/adb/adbhide/safety_disable ] && exit 0
CONF=/data/adb/adbhide/blacklist.conf
UIDS=/data/adb/adbhide/uids.txt

LIST=""
CONF_OK=0
CONF_HAS=0
PM_OK=0
if [ -r "$CONF" ]; then
    CONF_OK=1
    # pm may not answer yet when service.sh runs; wait for it
    i=0
    PM_LIST=""
    while [ $i -lt 12 ]; do
        PM_LIST=$(pm list packages -U 2>/dev/null)
        [ -n "$PM_LIST" ] && break
        i=$((i + 1))
        sleep 5
    done
    [ -n "$PM_LIST" ] && PM_OK=1
    while IFS= read -r line; do
        case "$line" in ''|'#'*) continue;; esac
        pkg=$(echo "$line" | tr -d ' ')
        [ -n "$pkg" ] || continue
        CONF_HAS=1
        uids=$(echo "$PM_LIST" | sed -n "s/^package:$pkg uid:\([0-9,]*\)$/\\1/p" | head -n1)
        if [ -n "$uids" ]; then
            for u in $(echo "$uids" | tr ',' ' '); do
                LIST="${LIST}${LIST:+,}$u"
            done
        else
            adb_log sync "package not installed: $pkg"
        fi
    done <"$CONF"
else
    adb_log sync "no blacklist.conf"
fi

# The list is owned by blacklist.conf. Two things must never empty it by
# accident: the app being uninstalled (nothing owns the list anymore) and an
# explicit opt-out. Everything else keeps the last good list, because an empty
# list means "hide nothing", not "hide nothing this boot".
APP_OK=0
pm list packages 2>/dev/null | grep -q "^package:com.blazkness.adbhide$" && APP_OK=1

if [ "$APP_OK" = 0 ] || [ -f /data/adb/adbhide/disabled ]; then
    LIST=""
    adb_log sync "hiding disabled, kernel list cleared"
elif [ -z "$LIST" ] && [ -s /data/adb/adbhide/uids.last ] &&
        { [ "$CONF_OK" = 0 ] || { [ "$CONF_HAS" = 1 ] && [ "$PM_OK" = 0 ]; }; }; then
    # Only a missing/unreadable config or an unanswered pm falls back to the
    # last good list. An existing config with no entries means the user cleared
    # the list on purpose, and that has to clear the kernel list too.
    LIST=$(tr '\n' ',' </data/adb/adbhide/uids.last | sed 's/,$//')
    adb_log sync "blacklist unavailable, keeping last list [$LIST]"
fi

TMP="$UIDS.tmp"
printf '%s\n' "$LIST" | tr ',' '\n' | sed '/^$/d' >"$TMP"
chown root:root "$TMP" 2>/dev/null
chmod 600 "$TMP" 2>/dev/null
mv -f "$TMP" "$UIDS"

# Keep the last good list so service.sh still has targets to arm when an
# unclean shutdown truncates uids.txt. Never overwrite it with an empty list:
# an empty list means "layer inactive", not "remember nothing".
if [ -n "$LIST" ]; then
    LAST=/data/adb/adbhide/uids.last
    cp -f "$UIDS" "$LAST" 2>/dev/null
    chmod 600 "$LAST" 2>/dev/null
fi

if [ -w /proc/adbhide_uids ]; then
    echo "$LIST" >/proc/adbhide_uids 2>>"$ADBHIDE_LOG"
    _eff=$(tr '\n' ',' < /proc/adbhide_uids 2>/dev/null | sed 's/,$//')
    adb_log sync "configured=[$LIST] applied=[$_eff]"
else
    adb_log sync "/proc/adbhide_uids missing, list applies after boot"
fi

sh "$MODDIR/rules.sh"

# The app is the parent node: without it the modules say so in their
# description, so a half-installed stack is visible in the manager.
HAVE_APK=0
pm list packages 2>/dev/null | grep -q "^package:com.blazkness.adbhide$" && HAVE_APK=1

# The app owns the list. Without it there is nothing to read, so drop the
# config instead of leaving a stale blacklist behind.
if [ "$HAVE_APK" = 0 ]; then
    rm -f /data/adb/adbhide/blacklist.conf /data/adb/adbhide/uids.txt
    [ -w /proc/adbhide_uids ] && : > /proc/adbhide_uids
    adb_log sync "core app missing, config removed"
fi

set_desc() {
    _p="$1"
    [ -f "$_p" ] || return 0
    _d=$(sed -n 's/^description=//p' "$_p" | head -1)
    _d=${_d#未安装 AdbHide 核心应用; }
    if [ "$HAVE_APK" = 1 ]; then
        _new="$_d"
    else
        _new="未安装 AdbHide 核心应用; $_d"
    fi
    sed "s|^description=.*|description=$_new|" "$_p" > "$_p.tmp" 2>/dev/null &&         cat "$_p.tmp" > "$_p" && rm -f "$_p.tmp"
}

set_desc /data/adb/modules/adbhide_kmod/module.prop
set_desc /data/adb/modules/adbhide_native/module.prop
