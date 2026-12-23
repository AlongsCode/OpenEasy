package org.alongscode.media;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.util.ArrayDeque;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易支持库(id = "android_media", guid = "37c75e39d88147c6ad1ac8b124683361",
    permissions = {Manifest.permission.CAMERA},
    name = "安卓影像库", description = "拍照、选择与预览图片，用 ZXing 识别二维码。")
@易类型(slot = 0, name = "安卓影像")
public final class Media implements AutoCloseable {
    public interface Listener {
        void completed(@易参数(name = "操作") String action, @易参数(name = "结果") String result,
                       @易参数(name = "错误") String error, @易参数(name = "取消") boolean canceled);
    }

    public interface PhotoListener {
        void ready(@易参数(name = "图片") Photo photo);
    }

    private static final Handler main = new Handler(Looper.getMainLooper());
    static final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final ArrayDeque<Photo> recent = new ArrayDeque<>();
    private volatile Listener listener;
    private volatile PhotoListener photoListener;
    private volatile boolean closed;
    private boolean busy;

    @主线程 @易命令(slot = 0, name = "拍照", description = "申请相机权限，拍下的 JPEG 保存到应用缓存。")
    public void capture() { start("拍照"); }

    @主线程 @易命令(slot = 1, name = "选择图片", description = "通过系统文件选择器打开图片。")
    public void pick() { start("选择图片"); }

    @主线程 @易命令(slot = 2, name = "扫码", description = "申请相机权限，扫描二维码或条码。")
    public void scan() { start("扫码"); }

    @主线程 @易事件(slot = 3, name = "操作完成",
        description = "拍照和选图返回图片地址，扫码返回内容。取消与错误单独报告。")
    public void setListener(Listener value) { listener = value; }

    @易命令(slot = 4, name = "取图片", description = "按操作完成事件传入的地址取得最近打开的图片。")
    public synchronized Photo get(@易参数(name = "图片地址") String address) {
        for (Photo item : recent) if (item.address().equals(address)) return item;
        return new Photo();
    }

    @主线程 @易命令(slot = 5, name = "预览图片")
    public void preview(@易参数(name = "图片") Photo photo) { previewAlbum(new Photo[]{photo}); }

    @易命令(slot = 6, name = "取最近图片", description = "最多返回八张图片，最新的一张在前。")
    public synchronized Photo[] history() { return recent.toArray(new Photo[0]); }

    @易事件(slot = 7, name = "图片就绪")
    public void setPhotoListener(PhotoListener value) { photoListener = value; }

    @主线程 @易命令(slot = 12, name = "预览图集")
    public void previewAlbum(@易参数(name = "图片列表") Photo[] images) {
        if (images == null || images.length == 0) return;
        Activity activity = EasyAndroid.getActivity();
        ImageView view = new ImageView(activity);
        FrameLayout frame = new FrameLayout(activity);
        // Keep the buttons still when switching between portrait and landscape photos.
        int height = Math.round(activity.getResources().getDisplayMetrics().heightPixels * .6f);
        frame.addView(view, FrameLayout.LayoutParams.MATCH_PARENT, height);
        AlertDialog.Builder builder = new AlertDialog.Builder(activity)
            .setView(frame).setPositiveButton("关闭", null);
        if (images.length > 1)
            builder.setTitle("图片 1 / " + images.length)
                .setNeutralButton("上一张", null).setNegativeButton("下一张", null);
        AlertDialog dialog = builder.show();
        class Preview {
            int selected;
            Future<?> loading;
            void move(int step) {
                selected = (selected + step + images.length) % images.length;
                int page = selected;
                if (images.length > 1) dialog.setTitle("图片 " + (page + 1) + " / " + images.length);
                view.setImageDrawable(null);
                if (loading != null) loading.cancel(false);
                loading = worker.submit(() -> {
                    Bitmap bitmap;
                    try {
                        bitmap = images[page] == null ? null : images[page].decode();
                    } catch (IOException | RuntimeException error) {
                        bitmap = null;
                    }
                    Bitmap result = bitmap;
                    main.post(() -> {
                        if (closed || !dialog.isShowing() || selected != page) return;
                        if (result == null) Toast.makeText(activity, "无法读取图片", Toast.LENGTH_SHORT).show();
                        else view.setImageBitmap(result);
                    });
                });
            }
        }
        Preview preview = new Preview();
        EasyAndroid.Registration lifecycle = EasyAndroid.observe(stage -> {
            if (stage == EasyAndroid.Stage.DESTROY) dialog.dismiss();
        });
        dialog.setOnDismissListener(d -> {
            lifecycle.close();
            if (preview.loading != null) preview.loading.cancel(false);
        });
        if (images.length > 1) {
            dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> preview.move(-1));
            dialog.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(v -> preview.move(1));
        }
        preview.move(0);
    }

    private void start(String action) {
        if (closed) return;
        if (busy) {
            notifyResult(action, "", "请等待上一次操作完成", false);
            return;
        }
        busy = true;
        try {
            if (!action.equals("选择图片") &&
                    EasyAndroid.getActivity().checkSelfPermission(Manifest.permission.CAMERA)
                        != PackageManager.PERMISSION_GRANTED) {
                EasyAndroid.requestPermissions(new String[]{Manifest.permission.CAMERA}, (names, grants) -> {
                    if (grants.length == 0) finish(action, "", "", true);
                    else if (grants[0] != PackageManager.PERMISSION_GRANTED)
                        finish(action, "", "相机权限未授予", false);
                    else launch(action);
                });
            } else launch(action);
        } catch (RuntimeException e) {
            finish(action, "", "无法申请相机权限", false);
        }
    }

    private void launch(String action) {
        if (closed) return;
        try {
            Intent request = action.equals("选择图片")
                ? new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("image/*").addCategory(Intent.CATEGORY_OPENABLE)
                : new Intent(EasyAndroid.getActivity(), CameraActivity.class).putExtra("scan", action.equals("扫码"));
            EasyAndroid.launch(request, (code, data) -> {
                if (closed) return;
                if (code == Activity.RESULT_CANCELED) {
                    finish(action, "", "", true);
                } else if (code != Activity.RESULT_OK || data == null) {
                    finish(action, "", "无法完成" + action, false);
                } else if (action.equals("扫码")) {
                    finish(action, data.getStringExtra("text"), "", false);
                } else {
                    Uri uri = action.equals("拍照") ? Uri.fromFile(new File(data.getStringExtra("path"))) : data.getData();
                    if (uri == null || (action.equals("选择图片") && !"content".equals(uri.getScheme()))) {
                        finish(action, "", "未取得图片", false);
                        return;
                    }
                    worker.execute(() -> open(action, uri));
                }
            });
        } catch (RuntimeException e) {
            finish(action, "", "无法启动" + action, false);
        }
    }

    private void open(String action, Uri source) {
        try {
            Photo photo = new Photo(source);
            main.post(() -> {
                synchronized (this) {
                    if (closed) return;
                    recent.addFirst(photo);
                    if (recent.size() > 8) recent.removeLast();
                }
                PhotoListener target = photoListener;
                if (target != null) target.ready(photo);
                finish(action, photo.address(), "", false);
            });
        } catch (IOException | RuntimeException e) {
            main.post(() -> finish(action, "", "无法打开图片", false));
        }
    }

    private void finish(String action, String result, String error, boolean canceled) {
        busy = false;
        notifyResult(action, result, error, canceled);
    }

    private void notifyResult(String action, String result, String error, boolean canceled) {
        Listener target = listener;
        if (!closed && target != null) target.completed(action, result, error, canceled);
    }

    @Override public synchronized void close() {
        closed = true;
        listener = null;
        photoListener = null;
        recent.clear();
    }
}
