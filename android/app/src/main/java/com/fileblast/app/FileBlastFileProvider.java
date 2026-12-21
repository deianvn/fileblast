package com.fileblast.app;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;

/**
 * Lightweight, zero-dependency ContentProvider that exposes only local files
 * explicitly opened by the user via unguessable per-session tokens.
 * Avoids Android 7+ FileUriExposedException when launching VLC, Mi Video,
 * Gallery, PDF viewers, etc.
 */
public final class FileBlastFileProvider extends ContentProvider {
    public static final String AUTHORITY = "com.fileblast.app.fileprovider";

    private static final class SharedEntry {
        final File file;
        final String mimeType;

        SharedEntry(File file, String mimeType) {
            this.file = file;
            this.mimeType = mimeType;
        }
    }

    private static final int MAX_ENTRIES = 64;
    private static final Map<String, SharedEntry> SHARED =
            new LinkedHashMap<String, SharedEntry>(32, 0.75f, true) {
                @Override
                protected boolean removeEldestEntry(Map.Entry<String, SharedEntry> eldest) {
                    return size() > MAX_ENTRIES;
                }
            };

    public static Uri registerFile(File file, String mimeType) {
        final String token = UUID.randomUUID().toString().replace("-", "");
        final String safeMime = (mimeType == null || mimeType.isEmpty())
                ? "application/octet-stream"
                : mimeType;
        synchronized (SHARED) {
            SHARED.put(token, new SharedEntry(file, safeMime));
        }
        return new Uri.Builder()
                .scheme("content")
                .authority(AUTHORITY)
                .appendPath(token)
                .appendPath(file.getName())
                .build();
    }

    private static SharedEntry lookup(Uri uri) {
        if (uri == null) return null;
        final List<String> segs = uri.getPathSegments();
        if (segs == null || segs.isEmpty()) return null;
        final String token = segs.get(0);
        synchronized (SHARED) {
            return SHARED.get(token);
        }
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public String getType(Uri uri) {
        SharedEntry e = lookup(uri);
        return e != null ? e.mimeType : "application/octet-stream";
    }

    @Override
    public Cursor query(
            Uri uri,
            String[] projection,
            String selection,
            String[] selectionArgs,
            String sortOrder
    ) {
        SharedEntry e = lookup(uri);
        if (e == null || !e.file.exists()) {
            return null;
        }
        String[] cols = (projection != null && projection.length > 0)
                ? projection
                : new String[] { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE };
        MatrixCursor cursor = new MatrixCursor(cols, 1);
        Object[] row = new Object[cols.length];
        for (int i = 0; i < cols.length; ++i) {
            if (OpenableColumns.DISPLAY_NAME.equals(cols[i])) {
                row[i] = e.file.getName();
            } else if (OpenableColumns.SIZE.equals(cols[i])) {
                row[i] = e.file.length();
            } else {
                row[i] = null;
            }
        }
        cursor.addRow(row);
        return cursor;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        SharedEntry e = lookup(uri);
        if (e == null || !e.file.exists() || !e.file.isFile()) {
            throw new FileNotFoundException("Shared file not found for URI: " + uri);
        }
        return ParcelFileDescriptor.open(e.file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        throw new UnsupportedOperationException("Read-only provider");
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("Read-only provider");
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("Read-only provider");
    }
}
