package com.blazkness.adbhide;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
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
}
