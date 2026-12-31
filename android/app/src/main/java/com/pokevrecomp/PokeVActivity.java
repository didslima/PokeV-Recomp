// PokeV-Recomp Android activity: wraps SDL3's SDLActivity, unpacks shipped resources into
// internal storage, bridges SAF game-file selection/import, and configures runtime env vars.
// Adapted from peiikai/LASRecomp (MIT).
package com.pokevrecomp;

import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

public class PokeVActivity extends SDLActivity {
    private static final String TAG = "PokeVRecomp";
    private static final int REQ_PICK_FOLDER = 1001;

    private static native void nativeFolderPicked(String uri);
    private static native void nativeImportProgress(long done, long total);
    private static native boolean nativeImportCancelled();

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3", "shaderc_shared", "avutil", "avcodec", "avformat", "swscale", "main"
        };
    }

    @Override
    protected void onCreate(Bundle state) {
        try {
            copyAssets("res", new File(getFilesDir(), "res"));
            Os.setenv("LARECOMP_NATIVE_LIB_DIR", getApplicationInfo().nativeLibraryDir, true);
            Os.setenv("LARECOMP_ANDROID_FILES_DIR", getFilesDir().getAbsolutePath(), true);
            String sd = "";
            for (File f : getExternalFilesDirs(null)) {
                if (f != null && Environment.isExternalStorageRemovable(f) &&
                    Environment.MEDIA_MOUNTED.equals(Environment.getExternalStorageState(f))) {
                    sd = f.getAbsolutePath();
                    break;
                }
            }
            Os.setenv("LARECOMP_ANDROID_SD_DIR", sd, true);
            Os.setenv("LARECOMP_ANDROID_TABLET",
                      getResources().getConfiguration().smallestScreenWidthDp >= 600 ? "1" : "0", true);

            Intent intent = getIntent();
            if (intent != null && intent.hasExtra("RECOMPLAUNCHER")) {
                Os.setenv("RECOMPLAUNCHER", String.valueOf(intent.getStringExtra("RECOMPLAUNCHER")), true);
            }
            boolean debuggable = (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
            Bundle extras = debuggable && intent != null ? intent.getExtras() : null;
            if (extras != null) {
                for (String k : extras.keySet()) {
                    if (k.startsWith("LARECOMP_") && extras.get(k) != null) {
                        Os.setenv(k, String.valueOf(extras.get(k)), true);
                        Log.i(TAG, "launch switch " + k + "=" + extras.get(k));
                    }
                }
            }
        } catch (IOException | ErrnoException e) {
            Log.e(TAG, "Failed to initialize app files/env: " + e);
        }
        super.onCreate(state);
        setWindowStyle(true);
        applyImmersive();
        getWindow().getDecorView().post(this::applyImmersive);
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersive();
        getWindow().getDecorView().post(this::applyImmersive);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersive();
    }

    @Override
    protected boolean sendCommand(int command, Object data) {
        if (command == COMMAND_CHANGE_WINDOW_STYLE) {
            // SDL calls setWindowStyle(false) on startup and window changes, setting FLAG_FORCE_NOT_FULLSCREEN
            // and clearing immersive flags. Keep the game permanently fullscreen instead.
            SDLActivity.mFullscreenModeActive = true;
            runOnUiThread(this::applyImmersive);
            return true;
        }
        boolean ok = super.sendCommand(command, data);
        if (command == COMMAND_TEXTEDIT_HIDE) {
            runOnUiThread(this::applyImmersive);
            getWindow().getDecorView().postDelayed(this::applyImmersive, 200);
        }
        return ok;
    }

    private void applyImmersive() {
        Window window = getWindow();
        if (window == null) return;
        SDLActivity.mFullscreenModeActive = true;
        window.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        window.clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
        WindowManager.LayoutParams lp = window.getAttributes();
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        window.setAttributes(lp);
        window.setDecorFitsSystemWindows(false);
        WindowInsetsController ctrl = window.getInsetsController();
        if (ctrl != null) {
            ctrl.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
            ctrl.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
        excludeSystemGestures(window.getDecorView());
        disableFocusHighlight();
    }

    // The on-screen sticks reach the screen's edges: ask the system not to read a drag from there as "back".
    private void excludeSystemGestures(View v) {
        v.post(() -> v.setSystemGestureExclusionRects(
            java.util.Collections.singletonList(new android.graphics.Rect(0, 0, v.getWidth(), v.getHeight()))));
    }

    private void disableFocusHighlight() {
        // After IME dismissal, SDLSurface keeps focus and Android draws the default green focus border on its edges.
        View decor = getWindow() != null ? getWindow().getDecorView() : null;
        if (decor != null) clearFocusHighlightTree(decor);
        if (mSurface != null) mSurface.setDefaultFocusHighlightEnabled(false);
    }

    private static void clearFocusHighlightTree(View v) {
        v.setDefaultFocusHighlightEnabled(false);
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) clearFocusHighlightTree(g.getChildAt(i));
        }
    }

    private void copyAssets(String src, File dst) throws IOException {
        AssetManager am = getAssets();
        String[] entries = am.list(src);
        if (entries == null || entries.length == 0) {
            File parent = dst.getParentFile();
            if (parent != null) parent.mkdirs();
            try (InputStream in = am.open(src); OutputStream out = new FileOutputStream(dst)) {
                byte[] buf = new byte[65536];
                for (int r; (r = in.read(buf)) > 0; ) out.write(buf, 0, r);
            }
            return;
        }
        dst.mkdirs();
        for (String name : entries) {
            copyAssets(src + "/" + name, new File(dst, name));
        }
    }

    public void restartApp() {
        Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (launch == null) return;
        launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(launch);
        Runtime.getRuntime().exit(0);
    }

    public void openUrl(String url) {
        runOnUiThread(() -> {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            } catch (Exception e) {
                Log.e(TAG, "openUrl failed: " + e);
            }
        });
    }

    public void showDriverError(String text) {
        runOnUiThread(() -> new AlertDialog.Builder(this)
            .setTitle("PokeV-Recomp — Vulkan Driver Error")
            .setMessage(text)
            .setPositiveButton("Close", (d, w) -> finish())
            .show());
    }

    public void pickGameFolder() {
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            startActivityForResult(i, REQ_PICK_FOLDER);
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQ_PICK_FOLDER) {
            if (resultCode == RESULT_OK && data != null && data.getData() != null) {
                Uri uri = data.getData();
                try {
                    getContentResolver().takePersistableUriPermission(
                        uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) {}
                nativeFolderPicked(uri.toString());
            } else {
                nativeFolderPicked(null);
            }
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    private static class Doc {
        final String id, name, mime;
        final long size;
        Doc(String id, String name, String mime, long size) {
            this.id = id; this.name = name; this.mime = mime; this.size = size;
        }
        boolean isDir() { return DocumentsContract.Document.MIME_TYPE_DIR.equals(mime); }
    }

    private List<Doc> children(Uri tree, String id) {
        List<Doc> out = new ArrayList<>();
        Uri u = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
        String[] cols = {
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE
        };
        try (Cursor c = getContentResolver().query(u, cols, null, null, null)) {
            while (c != null && c.moveToNext()) {
                out.add(new Doc(c.getString(0), c.getString(1), c.getString(2), c.isNull(3) ? 0 : c.getLong(3)));
            }
        }
        out.sort((a, b) -> a.name.compareTo(b.name));
        return out;
    }

    private static boolean junk(String name) {
        return name.startsWith("._") || name.equals(".DS_Store");
    }

    private static Doc child(List<Doc> kids, String name) {
        for (Doc d : kids) if (d.name.equals(name)) return d;
        return null;
    }

    private boolean sawPackages;
    private void findGame(Uri tree, Doc dir, int depth, Doc[] found) {
        if (depth > 4) return;
        List<Doc> kids = children(tree, dir.id);
        if (found[0] == null && child(kids, "main") != null && child(kids, "main.npdm") != null) found[0] = dir;
        if (found[1] == null) {
            Doc rb = child(kids, "romfs.bin");
            if (rb != null && !rb.isDir()) found[1] = rb;
        }
        if (found[2] == null) {
            Doc r = child(kids, "romfs");
            if (r != null && r.isDir()) found[2] = r;
        }
        for (Doc k : kids) {
            if (junk(k.name)) continue;
            String n = k.name.toLowerCase();
            if (n.endsWith(".xci") || n.endsWith(".nsp") || n.endsWith(".nca") || n.endsWith(".nsz") || n.endsWith(".xcz"))
                sawPackages = true;
            if (k.isDir() && !k.name.startsWith(".") && !k.name.equals("romfs"))
                findGame(tree, k, depth + 1, found);
        }
    }

    private long treeBytes(Uri tree, Doc doc) {
        if (!doc.isDir()) return doc.size;
        long n = 0;
        for (Doc k : children(tree, doc.id)) n += junk(k.name) ? 0 : treeBytes(tree, k);
        return n;
    }

    private long doneBytes, totalBytes;
    private boolean copyFile(ContentResolver cr, Uri tree, Doc doc, File dst) throws IOException {
        if (nativeImportCancelled()) return false;
        File parent = dst.getParentFile();
        if (parent != null) parent.mkdirs();
        Uri u = DocumentsContract.buildDocumentUriUsingTree(tree, doc.id);
        byte[] buf = new byte[1 << 20];
        try (InputStream in = cr.openInputStream(u); OutputStream out = new FileOutputStream(dst)) {
            if (in == null) throw new IOException("Cannot open " + doc.name);
            for (int r; (r = in.read(buf)) > 0; ) {
                if (nativeImportCancelled()) return false;
                out.write(buf, 0, r);
                doneBytes += r;
                nativeImportProgress(doneBytes, totalBytes);
            }
        }
        return true;
    }

    private boolean copyTree(ContentResolver cr, Uri tree, Doc dir, File dst) throws IOException {
        dst.mkdirs();
        for (Doc k : children(tree, dir.id)) {
            if (nativeImportCancelled()) return false;
            if (junk(k.name)) continue;
            File out = new File(dst, k.name);
            if (k.isDir()) {
                if (!copyTree(cr, tree, k, out)) return false;
            } else {
                if (!copyFile(cr, tree, k, out)) return false;
            }
        }
        return true;
    }

    // Copies exefs/ and either romfs.bin (preferred) or romfs/ into dst.
    // Returns: 0 ok, 1 not found, 2 packages (.nsp/.xci), 3 error, -1 cancelled.
    public int importGameFiles(String uri, String dst) {
        try {
            Uri tree = Uri.parse(uri);
            Doc root = new Doc(DocumentsContract.getTreeDocumentId(tree), "", DocumentsContract.Document.MIME_TYPE_DIR, 0);
            Doc[] found = new Doc[3]; // [0]=exefs, [1]=romfs.bin, [2]=romfs/
            sawPackages = false;
            findGame(tree, root, 0, found);
            Doc romfs = found[1] != null ? found[1] : found[2];
            if (found[0] == null || romfs == null) return sawPackages ? 2 : 1;
            doneBytes = 0;
            totalBytes = treeBytes(tree, found[0]) + treeBytes(tree, romfs);
            nativeImportProgress(0, totalBytes);
            ContentResolver cr = getContentResolver();
            if (!copyTree(cr, tree, found[0], new File(dst, "exefs"))) return -1;
            if (romfs.isDir()) {
                if (!copyTree(cr, tree, romfs, new File(dst, "romfs"))) return -1;
            } else {
                if (!copyFile(cr, tree, romfs, new File(dst, "romfs.bin"))) return -1;
            }
            return 0;
        } catch (Exception e) {
            Log.e(TAG, "Game import failed: " + e);
            return 3;
        }
    }
}
