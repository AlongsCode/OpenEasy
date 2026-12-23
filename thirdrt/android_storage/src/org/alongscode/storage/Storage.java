package org.alongscode.storage;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.UriPermission;
import android.net.Uri;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易支持库(id = "android_storage", guid = "65937cee3d7b4519ac74be86327d42e1",
    name = "安卓文档存储库", description = "通过系统文件选择器管理文档、目录和授权，向相册或下载目录导出文件。")
@易类型(slot = 0, name = "安卓存储")
public final class Storage implements AutoCloseable {
    public interface Result {
        void completed(@易参数(name = "操作") String action, @易参数(name = "地址") String address,
                       @易参数(name = "错误") String error, @易参数(name = "取消") boolean canceled);
    }

    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final ExecutorService WORKER = Executors.newSingleThreadExecutor();
    private static final int READ = Intent.FLAG_GRANT_READ_URI_PERMISSION;
    private static final int WRITE = Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
    private static final Document[] EMPTY = new Document[0];

    private volatile Document[] selection = EMPTY;
    private volatile Result onPick;
    private volatile Result onExport;
    private volatile boolean closed;
    private volatile Future<?> export;
    private boolean busy;

    @易属性(slot = 0, name = "文件目录", description = "应用私有文件目录的绝对路径。")
    public String files(@应用上下文 Context context) { return context.getFilesDir().getAbsolutePath(); }

    @易属性(slot = 1, name = "缓存目录", description = "系统可回收的应用缓存目录。")
    public String cache(@应用上下文 Context context) { return context.getCacheDir().getAbsolutePath(); }

    @易属性(slot = 2, name = "外部文件目录", description = "应用专属外部文件目录，不可用时返回空文本。")
    public String external(@应用上下文 Context context) {
        File dir = context.getExternalFilesDir(null);
        return dir == null ? "" : dir.getAbsolutePath();
    }

    @易属性(slot = 3, name = "外部缓存目录", description = "应用专属外部缓存目录，不可用时返回空文本。")
    public String externalCache(@应用上下文 Context context) {
        File dir = context.getExternalCacheDir();
        return dir == null ? "" : dir.getAbsolutePath();
    }

    @易属性(slot = 4, name = "无备份目录")
    public String noBackup(@应用上下文 Context context) { return context.getNoBackupFilesDir().getAbsolutePath(); }

    @易命令(slot = 5, name = "取文档", description = "使用系统返回的 content:// 地址或应用目录下的绝对路径。")
    public Document document(@易参数(name = "地址") String address) { return new Document(address); }

    @主线程 @易命令(slot = 6, name = "选择文档", description = "按 MIME 类型选择文件，结果通过选择完成事件返回。")
    public void select(@易参数(name = "类型", defaultValue = "*/*") String type,
                       @易参数(name = "允许多选", defaultValue = "false") boolean multiple) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
            .setType(type == null || type.isEmpty() ? "*/*" : type).putExtra(Intent.EXTRA_ALLOW_MULTIPLE, multiple);
        pick("选择文档", intent, multiple);
    }

    @主线程 @易命令(slot = 7, name = "选择目录", description = "结果为授权目录的树地址。")
    public void selectTree() {
        pick("选择目录", new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), false);
    }

    @主线程 @易命令(slot = 8, name = "创建文档", description = "请用户选择保存位置和名称，成功后需写入文档。")
    public void create(@易参数(name = "文件名") String name,
                       @易参数(name = "类型", defaultValue = "application/octet-stream") String type) {
        pick("创建文档", createIntent(name, type), false);
    }

    @易事件(slot = 9, name = "选择完成", description = "成功时地址为首项。取消和失败分别报告。")
    public void setOnPick(Result listener) { onPick = listener; }

    @易命令(slot = 10, name = "取选择结果", description = "最近一次选择的全部文档。取消或失败返回空数组。")
    public Document[] getSelection() { return selection.clone(); }

    @易命令(slot = 11, name = "保留授权", fallible = true, description = "对系统授予的原始地址保留读取权，按需保留写入权。")
    public void persist(@易参数(name = "地址") String address,
                        @易参数(name = "允许写入", defaultValue = "false") boolean writable) {
        resolver().takePersistableUriPermission(content(address), writable ? READ | WRITE : READ);
    }

    @易命令(slot = 12, name = "释放授权", fallible = true, description = "释放该地址已保留的读写权限。")
    public boolean release(@易参数(name = "地址") String address) {
        Uri target = content(address);
        ContentResolver resolver = resolver();
        for (UriPermission grant : resolver.getPersistedUriPermissions()) {
            if (!target.equals(grant.getUri())) continue;
            int flags = (grant.isReadPermission() ? READ : 0) | (grant.isWritePermission() ? WRITE : 0);
            resolver.releasePersistableUriPermission(target, flags);
            return true;
        }
        return false;
    }

    @易命令(slot = 13, name = "取授权文档", description = "列出应用已保留访问权的文档和目录。")
    public Document[] grants() {
        ArrayList<Document> docs = new ArrayList<>();
        for (UriPermission grant : resolver().getPersistedUriPermissions())
            docs.add(new Document(grant.getUri().toString()));
        return docs.toArray(EMPTY);
    }

    @主线程 @易命令(slot = 14, name = "导出到下载目录", description = "后台复制，Android 9 由用户选择目标。结果经导出完成事件返回。")
    public void download(@易参数(name = "来源地址") String source, @易参数(name = "文件名") String name,
                         @易参数(name = "类型", defaultValue = "application/octet-stream") String type) {
        export("导出到下载目录", source, name, type, false);
    }

    @主线程 @易命令(slot = 15, name = "保存到相册", description = "图片或视频的 MIME 类型须与内容匹配。Android 9 由用户选择目标。")
    public void saveMedia(@易参数(name = "来源地址") String source, @易参数(name = "文件名") String name,
                          @易参数(name = "类型") String type) {
        export("保存到相册", source, name, type, true);
    }

    @易事件(slot = 16, name = "导出完成", description = "地址为已写入的目标文档。失败或取消时地址为空。")
    public void setOnExport(Result listener) { onExport = listener; }

    static ContentResolver resolver() { return EasyAndroid.getContext().getContentResolver(); }

    static Uri content(String address) {
        Uri uri = Uri.parse(address == null ? "" : address);
        if (!ContentResolver.SCHEME_CONTENT.equals(uri.getScheme()) || uri.getAuthority() == null
                || uri.getAuthority().isEmpty()) throw new IllegalArgumentException("文档地址无效");
        return uri;
    }

    private static Intent createIntent(String name, String type) {
        return new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
            .setType(type).putExtra(Intent.EXTRA_TITLE, name);
    }

    private static String error(Exception e) {
        String detail = e.getMessage();
        return detail == null || detail.isEmpty() ? e.getClass().getSimpleName() : detail;
    }

    private void notifyResult(boolean export, String action, String address, String error, boolean canceled) {
        Result listener = export ? onExport : onPick;
        if (!closed && listener != null) listener.completed(action, address, error, canceled);
    }

    private boolean begin(boolean exporting, String action) {
        if (closed) return false;
        if (busy) {
            notifyResult(exporting, action, "", "请等待上一次操作完成", false);
            return false;
        }
        busy = true;
        if (!exporting) selection = EMPTY;
        return true;
    }

    private void finish(boolean exporting, String action, String address, String error, boolean canceled) {
        busy = false;
        notifyResult(exporting, action, address, error, canceled);
    }

    private void pick(String action, Intent intent, boolean multiple) {
        if (!begin(false, action)) return;
        try {
            intent.addFlags(READ | WRITE | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            EasyAndroid.launch(intent, (code, data) -> {
                if (closed) return;
                if (code == Activity.RESULT_CANCELED) {
                    finish(false, action, "", "", true);
                    return;
                }
                try {
                    LinkedHashSet<Uri> items = new LinkedHashSet<>();
                    if (code == Activity.RESULT_OK && data != null) {
                        if (data.getData() != null) items.add(data.getData());
                        ClipData clip = data.getClipData();
                        if (multiple && clip != null)
                            for (int i = 0; i < clip.getItemCount(); i++) items.add(clip.getItemAt(i).getUri());
                    }
                    if (items.isEmpty() || items.contains(null)) throw new IllegalArgumentException("未取得文档地址");
                    Document[] docs = new Document[items.size()];
                    int i = 0;
                    for (Uri item : items) docs[i++] = document(content(item.toString()).toString());
                    selection = docs;
                    finish(false, action, docs[0].address(), "", false);
                } catch (RuntimeException failure) {
                    finish(false, action, "", error(failure), false);
                }
            });
        } catch (RuntimeException failure) {
            finish(false, action, "", error(failure), false);
        }
    }

    private void export(String action, String source, String name, String type, boolean album) {
        if (!begin(true, action)) return;
        try {
            Document.validateName(name);
            if (type == null || type.indexOf('/') <= 0 || type.contains("*") || type.endsWith("/"))
                throw new IllegalArgumentException("请提供具体的文件类型");
            if (album && !type.startsWith("image/") && !type.startsWith("video/"))
                throw new IllegalArgumentException("只能保存图片或视频");
            Document input = document(source);
            if (Build.VERSION.SDK_INT >= 29) {
                copy(action, () -> Publisher.publish(input, name, type, album));
                return;
            }
            // Android 9 can export via a user-selected document without broad storage access.
            EasyAndroid.launch(createIntent(name, type), (code, data) -> {
                if (closed) return;
                if (code == Activity.RESULT_CANCELED) finish(true, action, "", "", true);
                else if (code != Activity.RESULT_OK || data == null || data.getData() == null)
                    finish(true, action, "", "未取得保存地址", false);
                else {
                    String target = data.getData().toString();
                    copy(action, () -> {
                        content(target);
                        input.copyTo(target);
                        return target;
                    });
                }
            });
        } catch (RuntimeException failure) {
            finish(true, action, "", error(failure), false);
        }
    }

    private interface Copy { String run() throws IOException; }

    private void copy(String action, Copy op) {
        export = WORKER.submit(() -> {
            try {
                String target = op.run();
                MAIN.post(() -> finish(true, action, target, "", false));
            } catch (IOException | RuntimeException failure) {
                MAIN.post(() -> finish(true, action, "", error(failure), false));
            }
        });
        if (closed) export.cancel(true);
    }

    @Override public void close() {
        closed = true;
        onPick = null;
        onExport = null;
        selection = EMPTY;
        Future<?> pending = export;
        if (pending != null) pending.cancel(true);
    }
}
