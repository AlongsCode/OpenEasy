package org.alongscode.storage;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Locale;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易类型(slot = 1, name = "安卓文档", description = "系统文档或应用专属文件，支持流式复制。")
public final class Document {
    private static final String DIRECTORY = DocumentsContract.Document.MIME_TYPE_DIR;
    private static final String BINARY = "application/octet-stream";
    private static final Document[] EMPTY = new Document[0];
    private volatile String address;
    private volatile Document[] children = EMPTY;

    public Document() { this(""); }
    Document(String address) { this.address = address == null ? "" : address; }

    @易属性(slot = 17, name = "地址", description = "选择器返回的 URI 保持原样，可用于保留授权。")
    public String address() { return address; }

    @易属性(slot = 18, name = "名称")
    public String name() throws IOException {
        Uri uri = resolve();
        if (local(uri)) return file(uri).getName();
        try (Cursor result = query(uri, OpenableColumns.DISPLAY_NAME)) {
            if (result != null && result.moveToFirst() && !result.isNull(0)) return result.getString(0);
        }
        return "";
    }

    @易属性(slot = 19, name = "类型", description = "返回 MIME 类型，未知时返回空文本。")
    public String type() throws IOException {
        Uri uri = resolve();
        if (!local(uri)) {
            String type = Storage.resolver().getType(uri);
            return type == null ? "" : type;
        }
        if (file(uri).isDirectory()) return DIRECTORY;
        String name = file(uri).getName();
        int dot = name.lastIndexOf('.');
        if (dot < 0) return "";
        String type = MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT));
        return type == null ? "" : type;
    }

    @易属性(slot = 20, name = "为目录")
    public boolean directory() throws IOException { return DIRECTORY.equals(type()); }

    @易命令(slot = 21, name = "取大小", fallible = true, description = "返回字节数，目录或大小未知时返回 -1。")
    public long size() throws IOException {
        Uri uri = resolve();
        if (local(uri)) {
            File file = file(uri);
            if (!file.exists()) throw new IOException("文件不存在");
            return file.isDirectory() ? -1L : file.length();
        }
        try (Cursor result = query(uri, OpenableColumns.SIZE)) {
            if (result == null || !result.moveToFirst()) throw new IOException("无法查询文档");
            return result.isNull(0) ? -1L : result.getLong(0);
        }
    }

    @易命令(slot = 22, name = "读取字节集", fallible = true, description = "默认最多读取 16 MiB。大文件请使用复制到。")
    public byte[] read(@易参数(name = "最大字节数", defaultValue = "16777216") int limit) throws IOException {
        if (limit < 0) throw new IllegalArgumentException("最大字节数不能为负数");
        try (InputStream input = openInput(resolve())) {
            ByteArrayOutputStream output = new ByteArrayOutputStream();
            transfer(input, output, limit);
            return output.toByteArray();
        }
    }

    @易命令(slot = 23, name = "写入字节集", fallible = true, description = "用新内容覆盖文档。")
    public void write(@易参数(name = "内容") byte[] bytes) throws IOException {
        if (bytes == null) throw new IllegalArgumentException("缺少内容");
        writeTo(resolve(), out -> out.write(bytes));
    }

    @易命令(slot = 24, name = "复制到", fallible = true, description = "分块复制到已授权的文档或应用专属文件，覆盖目标内容。")
    public void copyTo(@易参数(name = "目标地址") String target) throws IOException {
        Uri from = resolve();
        Uri to = new Document(target).resolve();
        if (from.equals(to) || sameDocument(from, to))
            throw new IllegalArgumentException("来源和目标是同一文档");
        try (InputStream input = openInput(from)) {
            writeTo(to, out -> transfer(input, out, Long.MAX_VALUE));
        }
    }

    @易命令(slot = 25, name = "读取目录", fallible = true, description = "更新目录快照并返回项目数。")
    public int list() throws IOException {
        children = EMPTY;
        Uri uri = resolve();
        ArrayList<Document> entries = new ArrayList<>();
        if (local(uri)) {
            File[] files = file(uri).listFiles();
            if (files == null) throw new IOException("无法列出目录");
            for (File child : files) entries.add(new Document(child.getAbsolutePath()));
        } else {
            Uri collection = DocumentsContract.buildChildDocumentsUriUsingTree(uri, DocumentsContract.getDocumentId(uri));
            try (Cursor result = query(collection, DocumentsContract.Document.COLUMN_DOCUMENT_ID)) {
                if (result == null) throw new IOException("无法读取目录");
                while (result.moveToNext()) {
                    Uri child = DocumentsContract.buildDocumentUriUsingTree(uri, result.getString(0));
                    entries.add(new Document(child.toString()));
                }
            }
        }
        children = entries.toArray(EMPTY);
        return entries.size();
    }

    @易命令(slot = 26, name = "取子文档", description = "返回最近一次读取目录的结果。")
    public Document[] children() { return children.clone(); }

    @易命令(slot = 27, name = "新建文件", fallible = true, description = "在本目录创建文件，返回新地址。")
    public String createFile(@易参数(name = "文件名") String name,
                             @易参数(name = "类型", defaultValue = BINARY) String type) throws IOException {
        if (type == null || type.isEmpty() || DIRECTORY.equals(type)) throw new IllegalArgumentException("文件类型无效");
        return create(name, type);
    }

    @易命令(slot = 28, name = "新建目录", fallible = true, description = "在本目录创建子目录，返回新地址。")
    public String mkdir(@易参数(name = "目录名") String name) throws IOException {
        return create(name, DIRECTORY);
    }

    @易命令(slot = 29, name = "重命名", fallible = true, description = "返回重命名后的地址，原有目录快照需重新读取。")
    public String rename(@易参数(name = "新名称") String name) throws IOException {
        validateName(name);
        Uri uri = movable();
        if (local(uri)) {
            File current = file(uri);
            File next = new File(current.getParentFile(), name);
            if (next.exists() || !current.renameTo(next)) throw new IOException("目标已存在或无法重命名");
            address = next.getAbsolutePath();
        } else {
            Uri renamed = DocumentsContract.renameDocument(Storage.resolver(), uri, name);
            if (renamed == null) throw new IOException("无法重命名文档");
            address = renamed.toString();
        }
        children = EMPTY;
        return address;
    }

    @易命令(slot = 30, name = "删除", fallible = true, description = "删除文件或空目录，不递归删除。")
    public void delete() throws IOException {
        Uri uri = movable();
        boolean ok;
        if (local(uri)) {
            ok = file(uri).delete();
        } else if (DocumentsContract.isDocumentUri(EasyAndroid.getContext(), uri)) {
            String mime = type();
            if (mime.isEmpty()) throw new IOException("无法确定文档类型");
            if (DIRECTORY.equals(mime) && list() != 0) throw new IOException("目录非空");
            ok = DocumentsContract.deleteDocument(Storage.resolver(), uri);
        } else {
            throw new IOException("只能删除授权的系统文档或应用专属文件");
        }
        if (!ok) throw new IOException("无法删除文档");
        children = EMPTY;
        address = "";
    }

    private String create(String name, String type) throws IOException {
        validateName(name);
        Uri uri = resolve();
        if (local(uri)) {
            File target = new File(file(uri), name);
            if (!(DIRECTORY.equals(type) ? target.mkdir() : target.createNewFile()))
                throw new IOException("目标已存在或无法创建");
            return target.getAbsolutePath();
        }
        Uri created = DocumentsContract.createDocument(Storage.resolver(), uri, type, name);
        if (created == null) throw new IOException("创建失败");
        return created.toString();
    }

    static void validateName(String name) {
        if (name == null || name.trim().isEmpty() || name.equals(".") || name.equals("..")
                || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || name.indexOf('\0') >= 0)
            throw new IllegalArgumentException("请提供不含路径的文件名");
    }

    private static boolean local(Uri uri) { return ContentResolver.SCHEME_FILE.equals(uri.getScheme()); }
    private static File file(Uri uri) { return new File(uri.getPath()); }

    // Tree grants refer to the tree itself, whereas provider operations need a document URI.
    private Uri resolve() throws IOException {
        String value = address;
        if (value.isEmpty()) throw new IOException("文档地址为空");
        Uri uri = value.startsWith("/") ? Uri.fromFile(new File(value)) : Uri.parse(value);
        if (local(uri)) return Uri.fromFile(privateFile(uri, false));
        uri = Storage.content(value);
        if (DocumentsContract.isTreeUri(uri) && uri.getPathSegments().size() == 2)
            return DocumentsContract.buildDocumentUriUsingTree(uri, DocumentsContract.getTreeDocumentId(uri));
        return uri;
    }

    private static File privateFile(Uri uri, boolean childOnly) throws IOException {
        Context context = EasyAndroid.getContext();
        if (uri.getPath() == null || !uri.getPath().startsWith("/")
                || (uri.getAuthority() != null && !uri.getAuthority().isEmpty()))
            throw new IOException("请提供应用文件的绝对路径");
        File value = file(uri).getCanonicalFile();
        String path = value.getPath();
        if (contains(context.getFilesDir(), path, childOnly) || contains(context.getCacheDir(), path, childOnly)
                || contains(context.getNoBackupFilesDir(), path, childOnly)
                || contains(context.getExternalFilesDir(null), path, childOnly)
                || contains(context.getExternalCacheDir(), path, childOnly)) return value;
        throw new IOException("请使用系统文件选择器访问应用目录之外的文件");
    }

    private static boolean contains(File root, String path, boolean childOnly) throws IOException {
        if (root == null) return false;
        String base = root.getCanonicalPath();
        return (!childOnly && path.equals(base)) || path.startsWith(base + File.separator);
    }

    private Uri movable() throws IOException {
        Uri uri = resolve();
        if (local(uri)) privateFile(uri, true);
        else if (DocumentsContract.isTreeUri(uri) &&
                 DocumentsContract.getTreeDocumentId(uri).equals(DocumentsContract.getDocumentId(uri)))
            throw new IOException("不能移动或删除授权根目录");
        return uri;
    }

    private static boolean sameDocument(Uri first, Uri second) {
        if (local(first) || local(second)) return false;
        Context context = EasyAndroid.getContext();
        return DocumentsContract.isDocumentUri(context, first)
            && DocumentsContract.isDocumentUri(context, second)
            && first.getAuthority().equals(second.getAuthority())
            && DocumentsContract.getDocumentId(first).equals(DocumentsContract.getDocumentId(second));
    }

    private static Cursor query(Uri uri, String column) {
        return Storage.resolver().query(uri, new String[]{column}, null, null, null);
    }

    private static InputStream openInput(Uri uri) throws IOException {
        InputStream input = local(uri) ? new FileInputStream(file(uri)) : Storage.resolver().openInputStream(uri);
        if (input == null) throw new IOException("无法打开来源文档");
        return input;
    }

    private interface Writer { void write(OutputStream output) throws IOException; }

    private static void writeTo(Uri uri, Writer writer) throws IOException {
        if (local(uri)) {
            File target = privateFile(uri, true);
            if (target.isDirectory()) throw new IOException("目标是目录");
            File pending = File.createTempFile(".openeasy-", ".tmp", target.getParentFile());
            try {
                try (FileOutputStream stream = new FileOutputStream(pending)) {
                    writer.write(stream);
                }
                Files.move(pending.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE,
                           StandardCopyOption.REPLACE_EXISTING);
            } catch (IOException | RuntimeException failure) {
                if (!pending.delete()) failure.addSuppressed(new IOException("未能清理临时文件"));
                throw failure;
            }
            return;
        }
        try (OutputStream output = Storage.resolver().openOutputStream(uri, "wt")) {
            if (output == null) throw new IOException("无法打开目标文档");
            writer.write(output);
        }
    }

    private static void transfer(InputStream input, OutputStream output, long limit) throws IOException {
        byte[] block = new byte[32 * 1024];
        int count;
        while ((count = input.read(block)) != -1) {
            if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException("复制已中断");
            if (count > limit) throw new IOException("文档超出读取上限，请使用复制到");
            output.write(block, 0, count);
            limit -= count;
        }
    }
}
