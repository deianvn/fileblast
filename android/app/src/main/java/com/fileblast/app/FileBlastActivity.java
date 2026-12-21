package com.fileblast.app;

import android.Manifest;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.KeyEvent;
import android.view.WindowInsets;
import android.widget.Toast;
import java.io.File;
import org.kit2d.Kit2DActivity;

public final class FileBlastActivity extends Kit2DActivity {
    private static final int REQ_LEGACY_STORAGE = 1001;
    private boolean promptedAllFilesAccess = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        getWindow().getDecorView().setBackgroundColor(Color.parseColor("#0A0F1A"));
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            @SuppressWarnings("deprecation")
            final int barColor = Color.parseColor("#0A0F1A");
            getWindow().setStatusBarColor(barColor);
            getWindow().setNavigationBarColor(barColor);
        }

        if (mLayout != null) {
            mLayout.setBackgroundColor(Color.parseColor("#0A0F1A"));
            mLayout.setOnApplyWindowInsetsListener((view, windowInsets) -> {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    Insets safe = windowInsets.getInsets(
                            WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                    view.setPadding(safe.left, safe.top, safe.right, safe.bottom);
                } else {
                    @SuppressWarnings("deprecation")
                    int left = windowInsets.getSystemWindowInsetLeft();
                    @SuppressWarnings("deprecation")
                    int top = windowInsets.getSystemWindowInsetTop();
                    @SuppressWarnings("deprecation")
                    int right = windowInsets.getSystemWindowInsetRight();
                    @SuppressWarnings("deprecation")
                    int bottom = windowInsets.getSystemWindowInsetBottom();
                    view.setPadding(left, top, right, bottom);
                }
                return windowInsets;
            });
            mLayout.requestApplyInsets();
        }

        ensureStoragePermission();
    }

    private void ensureStoragePermission() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (!Environment.isExternalStorageManager() && !promptedAllFilesAccess) {
                promptedAllFilesAccess = true;
                try {
                    Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                    intent.setData(Uri.parse("package:" + getPackageName()));
                    startActivity(intent);
                } catch (Exception ignored) {
                    try {
                        startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                    } catch (Exception ignoredAgain) {
                        // Continue gracefully with network mounts if settings intent unavailable.
                    }
                }
            }
        } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            if (checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE)
                    != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(
                        new String[] {
                            Manifest.permission.READ_EXTERNAL_STORAGE,
                            Manifest.permission.WRITE_EXTERNAL_STORAGE
                        },
                        REQ_LEGACY_STORAGE);
            }
        }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "main"
        };
    }

    // Called via JNI from the SDL thread to open a local file safely with content:// + MIME type.
    // When forceChooser is false (single tap), opens directly in the default app; when true (Open With),
    // always presents Android's app chooser.
    public boolean openLocalFileExternal(
            final String filePath,
            final String mimeType,
            final String title,
            final boolean forceChooser) {
        if (filePath == null || filePath.isEmpty()) {
            return false;
        }
        final File file = new File(filePath);
        if (!file.exists() || !file.isFile()) {
            return false;
        }
        final String safeMime = (mimeType == null || mimeType.isEmpty())
                ? "application/octet-stream"
                : mimeType;
        final Uri contentUri = FileBlastFileProvider.registerFile(file, safeMime);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                Intent viewIntent = new Intent(Intent.ACTION_VIEW);
                viewIntent.setDataAndType(contentUri, safeMime);
                viewIntent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
                if (title != null && !title.isEmpty()) {
                    viewIntent.putExtra("title", title);
                }
                viewIntent.putExtra("fileblast_local_path", filePath);
                if (forceChooser) {
                    Intent chooser = Intent.createChooser(viewIntent, title != null ? title : "Open with");
                    chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    startActivity(chooser);
                } else {
                    startActivity(viewIntent);
                }
            } catch (ActivityNotFoundException notFound) {
                try {
                    Intent fallback = new Intent(Intent.ACTION_VIEW);
                    fallback.setDataAndType(contentUri, "*/*");
                    fallback.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
                    Intent chooser = Intent.createChooser(fallback, title != null ? title : "Open with");
                    chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    startActivity(chooser);
                } catch (Exception ignored) {
                    Toast.makeText(
                            FileBlastActivity.this,
                            "No app found to open " + (title != null ? title : "file"),
                            Toast.LENGTH_SHORT
                    ).show();
                }
            } catch (Exception ignored) {
                // Ignore transient activity launch issues
            }
        });
        return true;
    }

    // Called via JNI from the SDL thread to stream a remote SMB/WebDAV/FTP file via localhost HTTP.
    // Never exposes remote credentials to third-party apps.
    public boolean openStreamUrlExternal(
            final String url,
            final String mimeType,
            final String title,
            final boolean forceChooser) {
        if (url == null || url.isEmpty()) {
            return false;
        }
        final String safeMime = (mimeType == null || mimeType.isEmpty())
                ? "application/octet-stream"
                : mimeType;
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                Intent viewIntent = new Intent(Intent.ACTION_VIEW);
                viewIntent.setDataAndType(Uri.parse(url), safeMime);
                viewIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                if (title != null && !title.isEmpty()) {
                    viewIntent.putExtra("title", title);
                }
                if (forceChooser) {
                    Intent chooser = Intent.createChooser(viewIntent, title != null ? title : "Open with");
                    chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    startActivity(chooser);
                } else {
                    startActivity(viewIntent);
                }
            } catch (ActivityNotFoundException notFound) {
                Toast.makeText(
                        FileBlastActivity.this,
                        "No app found to open " + (title != null ? title : "stream"),
                        Toast.LENGTH_SHORT
                ).show();
            } catch (Exception ignored) {
                // Ignore transient activity launch issues
            }
        });
        return true;
    }

    // Called via JNI from the SDL thread to launch MovieBlast directly for video files,
    // transferring remote credentials exclusively via an explicit Intent to com.movieblast.app.
    public boolean openInMovieBlast(
            final String mediaUri,
            final String fallbackStreamUrl,
            final String displayTitle,
            final String filenameEncoding,
            final String username,
            final String password,
            final String domain,
            final boolean hasCredentials,
            final boolean saveCredentials) {
        final boolean hasMedia = (mediaUri != null && !mediaUri.isEmpty());
        final boolean hasFallback = (fallbackStreamUrl != null && !fallbackStreamUrl.isEmpty());
        if (!hasMedia && !hasFallback) {
            return false;
        }

        final ComponentName target = new ComponentName(
                "com.movieblast.app",
                "com.movieblast.app.MovieBlastActivity");
        final Intent intent = new Intent("com.movieblast.action.PLAY_HANDOFF");
        intent.setComponent(target);
        if (getPackageManager().resolveActivity(intent, 0) == null) {
            return false;
        }

        intent.putExtra("media_uri", mediaUri != null ? mediaUri : "");
        intent.putExtra("fallback_stream_url", fallbackStreamUrl != null ? fallbackStreamUrl : "");
        intent.putExtra("display_title", displayTitle != null ? displayTitle : "");
        intent.putExtra("filename_encoding", filenameEncoding != null ? filenameEncoding : "");
        intent.putExtra("cred_username", username != null ? username : "");
        intent.putExtra("cred_password", password != null ? password : "");
        intent.putExtra("cred_domain", domain != null ? domain : "");
        intent.putExtra("has_credentials", hasCredentials);
        intent.putExtra("save_credentials", saveCredentials);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);

        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                startActivity(intent);
            } catch (Exception ignored) {
                // Ignore if MovieBlast was uninstalled concurrently
            }
        });
        return true;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() != KeyEvent.KEYCODE_BACK) {
            return super.dispatchKeyEvent(event);
        }
        if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) {
            onBackPressed();
        }
        return true;
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);
        onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);
    }
}
