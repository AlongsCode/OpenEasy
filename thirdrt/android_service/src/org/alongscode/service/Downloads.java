package org.alongscode.service;

import android.app.DownloadManager;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import java.io.File;
import java.io.IOException;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;

import static android.app.DownloadManager.*;

// DownloadManager owns the files and the network transfer. This object only owns
// the subscriptions of one EDK instance. Dropping it must not remove downloads.
final class Downloads implements AutoCloseable {
    private static final ScheduledExecutorService observer = Executors.newSingleThreadScheduledExecutor();
    private final AndroidService owner;
    private final Map<Long, Watch> active = new HashMap<>();
    private ScheduledFuture<?> timer;
    private boolean closed;

    Downloads(AndroidService owner) { this.owner = owner; }

    private static final class Watch {
        long last = -1;
        long total = -1;
    }

    private static DownloadManager manager(Context context) {
        DownloadManager service = context.getSystemService(DownloadManager.class);
        if (service == null) throw new IllegalStateException("系统下载服务不可用");
        return service;
    }

    private static File directory(Context context) throws IOException {
        File dir = context.getExternalFilesDir(Environment.DIRECTORY_DOWNLOADS);
        if (dir == null || !(dir.isDirectory() || dir.mkdirs()))
            throw new IOException("应用下载目录不可用");
        return dir.getCanonicalFile();
    }

    static long id(String value) {
        try {
            long id = Long.parseLong(value);
            if (id > 0) return id;
        } catch (NumberFormatException ignored) {}
        throw new IllegalArgumentException("下载任务号无效");
    }

    String start(Context context, String url, String name, boolean unmetered, boolean charging) throws IOException {
        Uri source = Uri.parse(url);
        if (!("http".equals(source.getScheme()) || "https".equals(source.getScheme()))
                || source.getHost() == null || source.getHost().isEmpty())
            throw new IllegalArgumentException("请提供完整的 HTTP 或 HTTPS 下载地址");
        if (name.trim().isEmpty() || !name.equals(name.trim()) || name.equals(".") || name.equals("..")
                || name.matches(".*[\\\\/:*?\"<>|].*") || name.chars().anyMatch(Character::isISOControl))
            throw new IllegalArgumentException("请输入不含目录的文件名");
        File root = directory(context);
        File dest = new File(root, name);
        if (!root.equals(dest.getCanonicalFile().getParentFile()) || dest.exists())
            throw new IOException("下载文件已存在或路径无效");
        Request request = new Request(source).setTitle(name)
                .setAllowedOverMetered(!unmetered)
                .setRequiresCharging(charging)
                .setDestinationInExternalFilesDir(context, Environment.DIRECTORY_DOWNLOADS, name)
                .setNotificationVisibility(Request.VISIBILITY_VISIBLE);
        long id = manager(context).enqueue(request);
        if (id <= 0) throw new IOException("系统没有接受下载任务");
        if (owner.observing()) watch(id);
        return Long.toString(id);
    }

    static final class State {
        final int status;
        final int reason;
        final long bytes;
        final long total;
        final String localUri;

        State(Cursor row) {
            status = row == null ? 0 : row.getInt(row.getColumnIndexOrThrow(COLUMN_STATUS));
            reason = row == null ? 0 : row.getInt(row.getColumnIndexOrThrow(COLUMN_REASON));
            bytes = row == null ? 0 : row.getLong(row.getColumnIndexOrThrow(COLUMN_BYTES_DOWNLOADED_SO_FAR));
            total = row == null ? -1 : row.getLong(row.getColumnIndexOrThrow(COLUMN_TOTAL_SIZE_BYTES));
            localUri = status == STATUS_SUCCESSFUL ? row.getString(row.getColumnIndexOrThrow(COLUMN_LOCAL_URI)) : null;
        }

        String name() {
            switch (status) {
                case STATUS_PENDING: return "等待";
                case STATUS_PAUSED: return "暂停";
                case STATUS_RUNNING: return "下载中";
                case STATUS_SUCCESSFUL: return "完成";
                case STATUS_FAILED: return "失败";
                default: return "不存在";
            }
        }

        String error() { return status == STATUS_FAILED ? "下载失败，系统原因码 " + reason : ""; }

        String path(Context context) throws IOException {
            if (status != STATUS_SUCCESSFUL) return "";
            Uri uri = Uri.parse(localUri == null ? "" : localUri);
            if (!"file".equals(uri.getScheme()) || uri.getPath() == null)
                throw new IOException("未取得下载文件路径");
            File file = new File(uri.getPath()).getCanonicalFile();
            if (!directory(context).equals(file.getParentFile()) || !file.isFile() || !file.canRead())
                throw new IOException("下载文件已移动或不可读取");
            return file.getPath();
        }
    }

    static State query(Context context, long id) {
        try (Cursor row = manager(context).query(new Query().setFilterById(id))) {
            if (row == null) throw new IllegalStateException("无法查询系统下载任务");
            return new State(row.moveToFirst() ? row : null);
        }
    }

    synchronized void watch(long id) {
        if (closed) throw new IllegalStateException("服务对象已释放");
        active.putIfAbsent(id, new Watch());
        refresh();
    }

    synchronized void unwatch(long id) {
        active.remove(id);
        refresh();
    }

    synchronized void refresh() {
        if (!closed && !active.isEmpty() && owner.observing()) {
            if (timer == null) timer = observer.scheduleWithFixedDelay(this::poll, 100, 650, TimeUnit.MILLISECONDS);
        } else if (timer != null) {
            timer.cancel(false);
            timer = null;
        }
    }

    boolean cancel(Context context, long id) {
        int status = query(context, id).status;
        if (status != STATUS_PAUSED && status != STATUS_PENDING && status != STATUS_RUNNING) return false;
        // The next query sees a missing row and reports cancellation once.
        return manager(context).remove(id) > 0;
    }

    private void poll() {
        Map<Long, Watch> snapshot;
        synchronized (this) { snapshot = new HashMap<>(active); }
        for (Map.Entry<Long, Watch> item : snapshot.entrySet()) {
            long id = item.getKey();
            Watch watch = item.getValue();
            String key = Long.toString(id);
            String path = "", error = "";
            boolean canceled = false;
            try {
                Context context = org.alongscode.openeasy.EasyAndroid.getContext();
                State state = query(context, id);
                synchronized (this) { if (active.get(id) != watch) continue; }
                if (state.status == STATUS_FAILED) error = state.error();
                else if (state.status == 0) canceled = true;
                else {
                    if (watch.last != state.bytes || watch.total != state.total) {
                        watch.last = state.bytes;
                        watch.total = state.total;
                        owner.progress(key, state.bytes, state.total);
                    }
                    if (state.status != STATUS_SUCCESSFUL) continue;
                    path = state.path(context);
                }
            } catch (IOException | RuntimeException problem) {
                error = problem.getMessage() == null ? "无法读取下载任务" : problem.getMessage();
            }
            synchronized (this) {
                if (active.get(id) != watch) continue;
                unwatch(id);
            }
            owner.complete(key, path, error, canceled);
        }
    }

    @Override public synchronized void close() {
        closed = true;
        active.clear();
        if (timer != null) timer.cancel(false);
        timer = null;
    }
}
