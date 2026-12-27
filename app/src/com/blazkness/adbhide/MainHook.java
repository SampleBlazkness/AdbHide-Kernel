package com.blazkness.adbhide;

import android.content.Intent;
import android.database.Cursor;
import android.database.CursorWrapper;
import android.hardware.usb.UsbManager;
import android.os.Binder;
import android.os.Bundle;
import android.os.Process;

import java.util.HashMap;
import java.util.Map;

import de.robv.android.xposed.IXposedHookLoadPackage;
import de.robv.android.xposed.XC_MethodHook;
import de.robv.android.xposed.XposedBridge;
import de.robv.android.xposed.XposedHelpers;
import de.robv.android.xposed.callbacks.XC_LoadPackage;

/**
 * Two independent layers.
 *
 * system_server: SettingsProvider.call() answers "0" for the adb-related
 * global settings, for every caller that is a normal app. This is on by
 * default, matching the original AdbHide behaviour - no per-app setup needed.
 *
 * any injected app: SystemProperties is rewritten so Java-level reads see the
 * same values the kernel module will report. Which apps get this layer is
 * decided by the LSPosed scope, exactly as before.
 */
public class MainHook implements IXposedHookLoadPackage {

    private static final String TAG = "AdbHide";
    static final String PROBE_KEY = "adbhide_hook_probe";
    static final String PROBE_STATE_KEY = "adbhide_props_state";
    private static final String PROPS_FILE = "/data/system/adbhide.props";
    private static final String SAFETY_FILE = "/data/system/adbhide.safety";
    private static final long PROPS_TTL_MS = 250L;
    private static long propsReadAt = 0L;
    private static boolean pMaster = true;
    private static boolean pDev = true;
    private static boolean pAdb = true;
    private static boolean pWifi = true;
    private static long pExpires = 0L;

    private static void loadProps() {
        long now = System.currentTimeMillis();
        if (now - propsReadAt < PROPS_TTL_MS) {
            return;
        }
        propsReadAt = now;
        try {
            java.io.BufferedReader r = new java.io.BufferedReader(
                    new java.io.FileReader(PROPS_FILE));
            boolean master = true, dev = true, adb = true, wifi = true;
            long expires = 0L;
            String line;
            while ((line = r.readLine()) != null) {
                int eq = line.indexOf('=');
                if (eq <= 0) {
                    continue;
                }
                String k = line.substring(0, eq).trim();
                String v = line.substring(eq + 1).trim();
                if ("master".equals(k)) {
                    master = "1".equals(v);
                } else if ("dev".equals(k)) {
                    dev = "1".equals(v);
                } else if ("adb".equals(k)) {
                    adb = "1".equals(v);
                } else if ("wifi".equals(k)) {
                    wifi = "1".equals(v);
                } else if ("expires".equals(k)) {
                    try {
                        expires = Long.parseLong(v);
                    } catch (Throwable ignored) {
                    }
                }
            }
            r.close();
            pMaster = master;
            pDev = dev;
            pAdb = adb;
            pWifi = wifi;
            pExpires = expires;
        } catch (Throwable ignored) {
        }
    }

    private static boolean safetyDisabled() {
        try {
            return new java.io.File(SAFETY_FILE).exists();
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static boolean masterOn() {
        if (safetyDisabled()) {
            return false;
        }
        loadProps();
        if (!pMaster) {
            return false;
        }
        return pExpires <= 0L || System.currentTimeMillis() < pExpires;
    }

    private static boolean spoofEnabled(String key) {
        if (!masterOn()) {
            return false;
        }
        if ("development_settings_enabled".equals(key)) {
            return pDev;
        }
        if ("adb_enabled".equals(key)) {
            return pAdb;
        }
        if ("adb_wifi_enabled".equals(key)) {
            return pWifi;
        }
        return true;
    }
    private static final String SYSTEM_PKG = "android";
    private static final String SETTINGS_PKG = "com.android.providers.settings";
    private static final String SPOOF_VALUE = "0";


    private static final String[] SETTINGS_KEYS = {
            "adb_enabled",
            "development_settings_enabled",
            "adb_wifi_enabled",
    };

    private static final Map<String, String> STRING_PROPS = new HashMap<>();
    private static final Map<String, String> INT_PROPS = new HashMap<>();

    static {
        STRING_PROPS.put("persist.sys.usb.config", "mtp");
        STRING_PROPS.put("sys.usb.config", "mtp");
        STRING_PROPS.put("sys.usb.state", "mtp");
        STRING_PROPS.put("init.svc.adbd", "stopped");
        STRING_PROPS.put("service.adb.tcp.port", "");
        STRING_PROPS.put("persist.adb.tcp.port", "");

        INT_PROPS.put("ro.debuggable", "0");
        INT_PROPS.put("ro.secure", "1");
        INT_PROPS.put("ro.adb.secure", "1");
    }

    @Override
    public void handleLoadPackage(XC_LoadPackage.LoadPackageParam lp) {
        if (lp == null || lp.packageName == null || safetyDisabled()) {
            return;
        }
        try {
            // System processes (uid < 10000) must never get the property layer:
            // it is meant for apps, and spoofing props inside telecom/settings
            // would change system behaviour. Only the settings provider matters.
            if (Process.myUid() < 10000) {
                if (SYSTEM_PKG.equals(lp.packageName) || SETTINGS_PKG.equals(lp.packageName)) {
                    hookSettingsProvider(lp);
                }
                if (SYSTEM_PKG.equals(lp.packageName)) {
                    hookUsbStateBroadcast(lp);
                }
                return;
            }
            hookSystemProperties(lp);
            hookNsd(lp);
        } catch (Throwable t) {
            XposedBridge.log(TAG + ": load " + lp.packageName + " failed: " + t);
        }
    }

    private static boolean isSpoofedKey(String key) {
        for (String k : SETTINGS_KEYS) {
            if (k.equals(key)) {
                return true;
            }
        }
        return false;
    }

    /**
     * ACTION_USB_STATE carries one boolean extra per enabled function, so a
     * device with USB debugging on advertises "adb" there even while every
     * property read is spoofed. Drop that single extra before the broadcast
     * leaves system_server; connected/configured and the other functions stay
     * untouched so the USB stack keeps working.
     */
    private static final ThreadLocal<Boolean> USB_EXTRA_GUARD = new ThreadLocal<>();

    private void hookUsbStateBroadcast(XC_LoadPackage.LoadPackageParam lp) {
        Class<?> intentCls;
        try {
            intentCls = Class.forName("android.content.Intent", false, lp.classLoader);
        } catch (Throwable t) {
            XposedBridge.log(TAG + ": Intent not found: " + t);
            return;
        }
        XposedBridge.hookAllMethods(intentCls, "putExtra", new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                if (!masterOn())
                    return;
                if (Boolean.TRUE.equals(USB_EXTRA_GUARD.get()))
                    return;
                if (param.args == null || param.args.length < 2)
                    return;
                if (!(param.args[0] instanceof String))
                    return;
                if (!"adb".equals(param.args[0]))
                    return;
                if (!Boolean.TRUE.equals(param.args[1]))
                    return;
                if (!(param.thisObject instanceof Intent))
                    return;
                Intent it = (Intent) param.thisObject;
                if (!"android.hardware.usb.action.USB_STATE".equals(it.getAction()))
                    return;
                USB_EXTRA_GUARD.set(Boolean.TRUE);
                try {
                    it.putExtra("adb", false);
                } catch (Throwable ignored) {
                } finally {
                    USB_EXTRA_GUARD.remove();
                }
            }
        });
        XposedBridge.log(TAG + ": USB_STATE hook installed");
    }

    private static final String[] SETTINGS_PROVIDERS = {
            "com.android.providers.settings.SettingsProvider",
            "com.android.providers.settings.hwext.HnSettingsProvider",
            "com.android.providers.settings.HwSettingsProvider",
    };

    private void hookSettingsProvider(XC_LoadPackage.LoadPackageParam lp) {
        Class<?> provider = null;
        for (String name : SETTINGS_PROVIDERS) {
            try {
                provider = Class.forName(name, false, lp.classLoader);
                XposedBridge.log(TAG + ": settings provider " + name);
                break;
            } catch (Throwable ignored) {
            }
        }
        if (provider == null) {
            XposedBridge.log(TAG + ": no settings provider class found");
            return;
        }

        XposedBridge.hookAllMethods(provider, "call", new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                try {
                    if (param.args == null || param.args.length < 2) {
                        return;
                    }
                    Object keyArg = param.args[1];
                    if (!(keyArg instanceof String)) {
                        return;
                    }
                    if (PROBE_STATE_KEY.equals(keyArg)) {
                        if (Binder.getCallingUid() < 10000) {
                            return;
                        }
                        loadProps();
                        Bundle state = new Bundle();
                        state.putString("value", (pMaster ? "1" : "0") + ","
                                + (pDev ? "1" : "0") + ","
                                + (pAdb ? "1" : "0") + ","
                                + (pWifi ? "1" : "0") + ","
                                + pExpires);
                        param.setResult(state);
                        return;
                    }
                    if (PROBE_KEY.equals(keyArg)) {
                        if (Binder.getCallingUid() < 10000) {
                            return;
                        }
                        Bundle probe = new Bundle();
                        probe.putString("value", "1");
                        param.setResult(probe);
                        return;
                    }
                    if (!isSpoofedKey((String) keyArg)) {
                        return;
                    }
                    if (!spoofEnabled((String) keyArg)) {
                        return;
                    }
                    // system / root / shell keep seeing the real value: adb
                    // debugging itself must not be broken by this module
                    if (Binder.getCallingUid() < 10000) {
                        return;
                    }
                    Object result = param.getResult();
                    Bundle bundle = (result instanceof Bundle) ? (Bundle) result : new Bundle();
                    bundle.putString("value", SPOOF_VALUE);
                    param.setResult(bundle);
                } catch (Throwable t) {
                    XposedBridge.log(TAG + ": call hook: " + t);
                }
            }
        });

        hookSettingsQuery(provider);
        XposedBridge.log(TAG + ": SettingsProvider.call hooks installed");
    }

    /**
     * SettingsProvider.query() is the path Settings.Global.getInt()/getString()
     * and raw ContentResolver.query() take. Only call() was spoofed before, so
     * a detector comparing the two saw call('0') != query('1') for adb_enabled.
     * Wrap the cursor for normal apps and report the same "0" for the three
     * keys; system/shell callers keep seeing the real settings.
     */
    private static final class SpoofCursor extends CursorWrapper {
        final String keyHint;

        SpoofCursor(Cursor c, String keyHint) {
            super(c);
            this.keyHint = keyHint;
        }

        private boolean hit(String column) {
            if (!"value".equals(column)) {
                return false;
            }
            String key = keyHint;
            if (key == null) {
                int nameIdx = getColumnIndex("name");
                if (nameIdx < 0) {
                    return false;
                }
                key = getString(nameIdx);
            }
            return key != null && isSpoofedKey(key) && spoofEnabled(key);
        }

        @Override
        public String getString(int columnIndex) {
            if (hit(getColumnName(columnIndex))) {
                return SPOOF_VALUE;
            }
            return super.getString(columnIndex);
        }

        @Override
        public int getInt(int columnIndex) {
            if (hit(getColumnName(columnIndex))) {
                return 0;
            }
            return super.getInt(columnIndex);
        }

        @Override
        public long getLong(int columnIndex) {
            if (hit(getColumnName(columnIndex))) {
                return 0L;
            }
            return super.getLong(columnIndex);
        }
    }

    private static String keyFromQueryArgs(Object[] args) {
        if (args == null) {
            return null;
        }
        for (Object a : args) {
            if (a instanceof String && isSpoofedKey((String) a)) {
                return (String) a;
            }
            if (a instanceof String[]) {
                for (String s : (String[]) a) {
                    if (s != null && isSpoofedKey(s)) {
                        return s;
                    }
                }
            }
        }
        return null;
    }

    private static void hookSettingsQuery(Class<?> provider) {
        XC_MethodHook hook = new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                try {
                    Object result = param.getResult();
                    if (!(result instanceof Cursor)) {
                        return;
                    }
                    if (Binder.getCallingUid() < 10000) {
                        return;
                    }
                    param.setResult(new SpoofCursor((Cursor) result,
                            keyFromQueryArgs(param.args)));
                } catch (Throwable t) {
                    XposedBridge.log(TAG + ": query hook: " + t);
                }
            }
        };
        // Some vendor SettingsProviders override call() but inherit query();
        // hook the query methods on the provider class and its SettingsProvider
        // ancestors too.
        for (Class<?> c = provider; c != null; c = c.getSuperclass()) {
            String cn = c.getName();
            if (cn.startsWith("android.") || cn.startsWith("java.")) {
                break;
            }
            XposedBridge.hookAllMethods(c, "query", hook);
        }
        XposedBridge.log(TAG + ": SettingsProvider.query hooks installed");
    }

    private void hookSystemProperties(XC_LoadPackage.LoadPackageParam lp) {
        Class<?> props;
        try {
            props = Class.forName("android.os.SystemProperties", false, lp.classLoader);
        } catch (Throwable t) {
            return;
        }

        XposedBridge.hookAllMethods(props, "get", new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                if (!masterOn()) {
                    return;
                }
                String key = firstString(param);
                if (key == null) {
                    return;
                }
                String fake = STRING_PROPS.get(key);
                if (fake != null) {
                    param.setResult(fake);
                }
            }
        });

        XC_MethodHook intHook = new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                if (!masterOn()) {
                    return;
                }
                String key = firstString(param);
                if (key == null) {
                    return;
                }
                String fake = INT_PROPS.get(key);
                if (fake == null) {
                    return;
                }
                try {
                    param.setResult(Integer.parseInt(fake));
                } catch (Throwable ignored) {
                }
            }
        };
        XposedBridge.hookAllMethods(props, "getInt", intHook);
        XposedBridge.hookAllMethods(props, "getBoolean", new XC_MethodHook() {
            @Override
            protected void afterHookedMethod(MethodHookParam param) {
                if (!masterOn()) {
                    return;
                }
                String key = firstString(param);
                if (key == null) {
                    return;
                }
                String fake = INT_PROPS.get(key);
                if (fake != null) {
                    param.setResult("1".equals(fake));
                }
            }
        });

        HookState.appHooked = true;
        XposedBridge.log(TAG + ": SystemProperties hooks installed in " + lp.packageName);
    }

    private void hookNsd(XC_LoadPackage.LoadPackageParam lp) {
        try {
            Class<?> info = XposedHelpers.findClass("android.net.nsd.NsdServiceInfo", lp.classLoader);

            XC_MethodHook scrub = new XC_MethodHook() {
                @Override
                protected void afterHookedMethod(MethodHookParam param) {
                    Object r = param.getResult();
                    if (r instanceof String && ((String) r).contains("_adb")) {
                        param.setResult("_hidden._tcp");
                    }
                }
            };
            XposedHelpers.findAndHookMethod(info, "getServiceType", scrub);
            XposedHelpers.findAndHookMethod(info, "getServiceName", scrub);

            Class<?> listener = XposedHelpers.findClass(
                    "android.net.nsd.NsdManager$DiscoveryListener", lp.classLoader);
            Class<?> mgr = XposedHelpers.findClass("android.net.nsd.NsdManager", lp.classLoader);

            XposedHelpers.findAndHookMethod(mgr, "discoverServices", String.class, int.class,
                    listener, new XC_MethodHook() {
                        @Override
                        protected void beforeHookedMethod(MethodHookParam param) {
                            Object t = param.args[0];
                            if (t instanceof String
                                    && ((String) t).toLowerCase().contains("_adb")) {
                                param.setResult(null);
                                XposedBridge.log(TAG + ": blocked NsdManager discovery of " + t);
                            }
                        }
                    });

            XposedBridge.log(TAG + ": NsdManager hooks installed in " + lp.packageName);
        } catch (Throwable t) {
            XposedBridge.log(TAG + ": NsdManager hook failed: " + t);
        }
    }

    private static String firstString(XC_MethodHook.MethodHookParam param) {
        if (param.args == null || param.args.length == 0) {
            return null;
        }
        Object a = param.args[0];
        return (a instanceof String) ? (String) a : null;
    }
}
