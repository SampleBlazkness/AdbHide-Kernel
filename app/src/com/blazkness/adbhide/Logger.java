package com.blazkness.adbhide;

import android.content.Context;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/** Silent on-disk log. Rotates once the current file passes 10 MB. */
final class Logger {

    private static final long MAX_BYTES = 10L * 1024 * 1024;
    private static final Object LOCK = new Object();
    private static File current;

    private Logger() {
    }

    private static File file(Context c) {
        synchronized (LOCK) {
            if (current == null) {
                current = new File(c.getFilesDir(), "adbhide.log");
            }
            return current;
        }
    }

    static File currentFile(Context c) {
        return file(c);
    }

    static void log(Context c, String message) {
        if (c == null || message == null) {
            return;
        }
        File f = file(c);
        synchronized (LOCK) {
            try {
                if (f.length() > MAX_BYTES) {
                    File old = new File(f.getParentFile(), "adbhide.old.log");
                    if (old.exists()) {
                        old.delete();
                    }
                    f.renameTo(old);
                }
                String line = new SimpleDateFormat("MM-dd HH:mm:ss.SSS", Locale.US)
                        .format(new Date()) + "  " + message + "\n";
                FileOutputStream out = new FileOutputStream(f, true);
                out.write(line.getBytes("UTF-8"));
                out.close();
            } catch (Throwable ignored) {
            }
        }
    }

    private static void copy(File src, FileOutputStream out) {
        if (src == null || !src.isFile()) return;
        try {
            FileInputStream in = new FileInputStream(src);
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            in.close();
        } catch (Throwable ignored) {
        }
    }

    /**
     * Builds the file the existing export/share buttons send: manager log plus
     * module log, live kernel state/event ring, effective uid list and native
     * logcat, collected only at export time (no background drainer).
     */
    static File buildExport(Context c) {
        File out = new File(c.getCacheDir(), "adbhide-export.log");
        try {
            FileOutputStream os = new FileOutputStream(out);
            String head = "=== AdbHide log " + new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US)
                    .format(new Date()) + " (module " + moduleVersion() + ", app "
                    + appVersion(c) + ", Android " + android.os.Build.VERSION.RELEASE + ") ===\n";
            os.write(head.getBytes("UTF-8"));

            os.write("=== manager log ===\n".getBytes("UTF-8"));
            copy(file(c), os);
            File old = new File(c.getFilesDir(), "adbhide.old.log");
            if (old.isFile()) {
                os.write("=== manager log (older) ===\n".getBytes("UTF-8"));
                copy(old, os);
            }

            String cmd = "echo '=== module script log ==='; cat /data/adb/adbhide/adbhide.log 2>/dev/null"
                    + "; echo '=== configured uids (uids.txt) ==='; cat /data/adb/adbhide/uids.txt 2>/dev/null"
                    + "; echo '=== effective kernel uids (/proc/adbhide_uids) ==='; cat /proc/adbhide_uids 2>/dev/null"
                    + "; echo '=== kernel state (targets/hits/probes/counters) ==='; grep -v '^  ev ' /proc/adbhide_kmod 2>/dev/null"
                    + "; echo '=== kernel intercept events (oldest -> newest) ==='; grep '^  ev ' /proc/adbhide_kmod 2>/dev/null"
                    + "; echo '=== uid -> package map ==='; cmd package list packages -U 2>/dev/null"
                    + "; echo '=== native logcat (AdbHideNative) ==='; logcat -d -v time -s AdbHideNative 2>/dev/null";
            Process p = Runtime.getRuntime().exec(new String[]{"su", "-c", cmd});
            InputStream in = p.getInputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) os.write(buf, 0, n);
            in.close();
            p.waitFor();
            os.close();
            return out;
        } catch (Throwable t) {
            log(c, "buildExport failed: " + t);
            return file(c);
        }
    }

    private static String moduleVersion() {
        try {
            FileInputStream in = new FileInputStream("/data/adb/modules/adbhide/module.prop");
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            byte[] buf = new byte[1024];
            int n;
            while ((n = in.read(buf)) > 0) b.write(buf, 0, n);
            in.close();
            for (String l : new String(b.toByteArray(), "UTF-8").split("\n")) {
                if (l.startsWith("version=")) return l.substring(8).trim();
            }
        } catch (Throwable ignored) {
        }
        return "?";
    }

    private static String appVersion(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (Throwable ignored) {
            return "?";
        }
    }
}
