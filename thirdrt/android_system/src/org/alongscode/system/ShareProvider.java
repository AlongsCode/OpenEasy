package org.alongscode.system;

import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.nio.file.Files;
import java.util.List;
import java.util.Locale;
import java.util.UUID;
import java.util.concurrent.TimeUnit;
import org.alongscode.openeasy.EasyAndroid;

/** A granted URI names a read-only snapshot, never the caller's original path. */
public final class ShareProvider extends ContentProvider {
    private static final String DIRECTORY = "openeasy-share";
    private static final String[] COLUMNS = {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
    private static final String TOKEN = "[0-9a-f-]{36}";
    private static final long LIFETIME = TimeUnit.DAYS.toMillis(1);

    private static boolean inside(File file, File... roots) throws IOException {
        for (File root : roots) {
            if (root != null && file.getPath().startsWith(root.getCanonicalPath() + File.separator)) return true;
        }
        return false;
    }

    private static File source(Context context, String address) throws IOException {
        Uri uri = Uri.parse(address);
        if ("file".equals(uri.getScheme()) && uri.getPath() != null) address = uri.getPath();
        File path = new File(address);
        if (!path.isAbsolute()) throw new IllegalArgumentException("请选择应用文件或系统文档地址");
        File file = path.getCanonicalFile();
        if (!inside(file, context.getCacheDir(), context.getFilesDir())
                && !inside(file, context.getExternalCacheDirs())
                && !inside(file, context.getExternalFilesDirs(null)))
            throw new SecurityException("只能分享应用目录中的文件，其他文档请通过系统选择器授权");
        if (!file.isFile()) throw new FileNotFoundException("分享文件不存在");
        return file;
    }

    private static File directory(Context context) throws IOException {
        // Android may expose the same app directory under both /data/data and /data/user/0.
        File root = new File(context.getCacheDir().getCanonicalFile(), DIRECTORY);
        if (!root.getCanonicalFile().equals(root)) throw new IOException("无效的分享目录");
        return root;
    }

    private static Uri snapshot(Context context, File file, String mime) throws IOException {
        File root = directory(context);
        if (!root.isDirectory() && !root.mkdirs() && !root.isDirectory())
            throw new IOException("无法创建临时分享目录");
        long cutoff = System.currentTimeMillis() - LIFETIME;
        File[] files = root.listFiles();
        if (files != null) {
            for (File old : files) if (old.getName().matches(TOKEN) && old.lastModified() < cutoff) old.delete();
        }
        String token = UUID.randomUUID().toString();
        File copy = new File(root, token);
        try {
            Files.copy(file.toPath(), copy.toPath());
        } catch (IOException failure) {
            copy.delete();
            throw failure;
        }
        return new Uri.Builder().scheme("content").authority(context.getPackageName() + ".openeasy.share")
            .appendPath(token).appendPath(file.getName()).appendQueryParameter("type", mime).build();
    }

    static void launch(Context context, Intent intent, boolean share) {
        // Snapshotting runs on the caller's thread. Fail if the host went away meanwhile.
        EasyAndroid.getActivity();
        Intent target = share ? Intent.createChooser(intent, "分享给") : intent;
        context.startActivity(target.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    static void send(Context context, String address, String mime, boolean image, boolean share) throws IOException {
        Uri uri = Uri.parse(address);
        File file = null;
        if ("content".equals(uri.getScheme()) && uri.getAuthority() != null) {
            if (mime.isEmpty() || image) mime = context.getContentResolver().getType(uri);
        } else {
            file = source(context, address);
            if (mime.isEmpty() || image) {
                String name = file.getName();
                int dot = name.lastIndexOf('.');
                if (dot >= 0) mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(
                    name.substring(dot + 1).toLowerCase(Locale.ROOT));
            }
        }
        if (mime == null || mime.isEmpty()) mime = image ? "image/*" : "application/octet-stream";
        mime = Intent.normalizeMimeType(mime);
        if (image && !mime.startsWith("image/")) throw new IllegalArgumentException("文件不是图片");
        if (mime.indexOf('/') < 1) throw new IllegalArgumentException("媒体类型无效");
        if (file != null) uri = snapshot(context, file, mime);
        Intent intent = share
            ? new Intent(Intent.ACTION_SEND).setType(mime).putExtra(Intent.EXTRA_STREAM, uri)
            : new Intent(Intent.ACTION_VIEW).setDataAndType(uri, mime);
        intent.setClipData(ClipData.newRawUri("file", uri));
        launch(context, intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), share);
    }

    private File resolve(Uri uri) {
        List<String> path = uri.getPathSegments();
        if (path.size() != 2 || !path.get(0).matches(TOKEN)) return null;
        File file;
        try {
            file = new File(directory(getContext()), path.get(0));
            if (!file.getCanonicalFile().equals(file)) return null;
        } catch (IOException failure) {
            return null;
        }
        return file.isFile() && file.lastModified() >= System.currentTimeMillis() - LIFETIME ? file : null;
    }

    @Override public boolean onCreate() { return true; }

    @Override public String getType(Uri uri) {
        return resolve(uri) == null ? null : uri.getQueryParameter("type");
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException("仅可读取分享文件");
        File file = resolve(uri);
        if (file == null) throw new FileNotFoundException("分享已失效");
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public Cursor query(Uri uri, String[] projection, String sel, String[] args, String order) {
        String[] columns = projection == null ? COLUMNS : projection;
        MatrixCursor cursor = new MatrixCursor(columns, 1);
        File file = resolve(uri);
        if (file != null) {
            MatrixCursor.RowBuilder row = cursor.newRow();
            for (String column : columns) {
                if (OpenableColumns.DISPLAY_NAME.equals(column)) row.add(uri.getLastPathSegment());
                else if (OpenableColumns.SIZE.equals(column)) row.add(file.length());
                else row.add(null);
            }
        }
        return cursor;
    }

    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues values, String sel, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String sel, String[] args) { throw new UnsupportedOperationException(); }
}
