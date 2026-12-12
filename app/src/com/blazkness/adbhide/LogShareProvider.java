package com.blazkness.adbhide;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;

/**
 * Serves one file from cache/share to the system share sheet. A FileProvider
 * would need AndroidX, and file:// URIs are rejected on Android 7+.
 */
public class LogShareProvider extends ContentProvider {

    static final String AUTHORITY = "com.blazkness.adbhide.logshare";

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) {
        try {
            String name = uri.getLastPathSegment();
            if (name == null || name.contains("/") || name.contains("..")) {
                return null;
            }
            File f = new File(new File(getContext().getCacheDir(), "share"), name);
            return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
        } catch (Throwable t) {
            return null;
        }
    }

    @Override
    public String getType(Uri uri) {
        return "text/plain";
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        return null;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
