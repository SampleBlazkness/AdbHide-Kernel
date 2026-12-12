#!/system/bin/sh
# Shared port discovery for adbd / hdbd.
#
# Two vendor quirks this has to survive:
#   - Huawei/Honor ship their own debug bridge daemon (hdbd), not adbd.
#   - Wireless debugging stores its port in service.adb.tls.port; the legacy
#     service.adb.tcp.port is usually empty while wireless debugging is on.
#
# Order: live listener (adbd or hdbd) -> tls.port -> tcp.port -> 5555.
# Writing the result to the kernel parameter and reinstalling netfilter rules
# is the caller's job; service.sh repeats this every 10s because the wireless
# port changes on every toggle.

adbhide_detect_port() {
    _p=""
    if command -v ss >/dev/null 2>&1; then
        _p=$(ss -ltnp 2>/dev/null | awk '$1 == "LISTEN" && /(adbd|hdbd)/ {
            n = split($4, a, ":"); print a[n]; exit }')
    fi
    case "$_p" in ''|*[!0-9]*) _p="" ;; esac

    if [ -z "$_p" ]; then
        for _k in service.adb.tls.port service.adb.tcp.port; do
            _v=$(getprop "$_k" 2>/dev/null)
            case "$_v" in
                ''|*[!0-9]*) ;;
                *) _p=$_v; break ;;
            esac
        done
    fi

    case "$_p" in ''|*[!0-9]*) _p=5555 ;; esac
    echo "$_p"
}

# Keep the kernel-side /proc/net/tcp* filter and the netfilter rules on the
# same port. Silently does nothing when the module is not loaded.
adbhide_apply_port() {
    case "$1" in ''|*[!0-9]*) return 1 ;; esac
    if [ -w /sys/module/adbhide_kmod/parameters/adb_port ]; then
        echo "$1" >/sys/module/adbhide_kmod/parameters/adb_port 2>/dev/null
    fi
    return 0
}
