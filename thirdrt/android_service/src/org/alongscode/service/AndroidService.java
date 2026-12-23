package org.alongscode.service;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ResultReceiver;
import java.io.IOException;
import java.lang.ref.WeakReference;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易支持库(id = "android_service", guid = "4429b1dbccf4482e9de6eac1be8974e6",
    permissions = {"android.permission.INTERNET", "android.permission.POST_NOTIFICATIONS",
                   "android.permission.FOREGROUND_SERVICE", "android.permission.FOREGROUND_SERVICE_DATA_SYNC"},
    name = "安卓后台服务库", description = "系统下载、通知渠道、定时通知与前台数据同步。")
@易类型(slot = 0, name = "安卓服务")
public final class AndroidService implements AutoCloseable {
    public interface Progress {
        void onProgress(@易参数(name = "任务号") String id, @易参数(name = "已下载") double bytes,
                        @易参数(name = "总字节数") double total);
    }

    public interface Completed {
        void onComplete(@易参数(name = "任务号") String id, @易参数(name = "文件路径") String path,
                        @易参数(name = "错误") String error, @易参数(name = "取消") boolean canceled);
    }

    public interface Click {
        void onClick(@易参数(name = "编号") int id);
    }

    public interface Permission {
        void onResult(@易参数(name = "已允许") boolean granted, @易参数(name = "取消") boolean canceled);
    }

    public interface Sync {
        void onChange(@易参数(name = "运行中") boolean running, @易参数(name = "错误") String error);
    }

    private final Downloads downloads = new Downloads(this);
    private volatile Progress progress;
    private volatile Completed completed;
    private volatile Click click;
    private volatile Sync sync;
    private volatile Permission permission;
    private volatile boolean closed;
    private volatile String channel = Notices.DEFAULT;
    private EasyAndroid.Registration subscription;

    @易命令(slot = 0, name = "开始下载", fallible = true,
        description = "提交给系统下载管理器，返回可保存的任务号。文件名不含目录，使用应用专属下载目录。")
    public String download(@应用上下文 Context app, @易参数(name = "网址") String url,
                           @易参数(name = "文件名") String name,
                           @易参数(name = "仅非计费网络", defaultValue = "false") boolean unmetered,
                           @易参数(name = "仅充电时", defaultValue = "false") boolean charging) throws IOException {
        return downloads.start(app, url, name, unmetered, charging);
    }

    @易命令(slot = 1, name = "取消下载", fallible = true, description = "只能取消等待、暂停或进行中的下载。")
    public boolean cancel(@应用上下文 Context app, @易参数(name = "任务号") String id) {
        return downloads.cancel(app, Downloads.id(id));
    }

    @易命令(slot = 2, name = "取下载状态", fallible = true, description = "返回等待、下载中、暂停、完成、失败或不存在。")
    public String status(@应用上下文 Context app, @易参数(name = "任务号") String id) {
        return Downloads.query(app, Downloads.id(id)).name();
    }

    @易命令(slot = 3, name = "取下载文件", fallible = true, description = "返回已完成下载的可读路径，未完成时返回空文本。")
    public String path(@应用上下文 Context app, @易参数(name = "任务号") String id) throws IOException {
        return Downloads.query(app, Downloads.id(id)).path(app);
    }

    @易命令(slot = 4, name = "取下载错误", fallible = true, description = "下载失败时返回系统原因码及说明。")
    public String error(@应用上下文 Context app, @易参数(name = "任务号") String id) {
        return Downloads.query(app, Downloads.id(id)).error();
    }

    @易命令(slot = 5, name = "监听下载", fallible = true, description = "凭任务号恢复进度及完成事件，已完成的任务会再次返回结果。")
    public void watch(@易参数(name = "任务号") String id) { downloads.watch(Downloads.id(id)); }

    @易命令(slot = 6, name = "停止监听下载", fallible = true, description = "停止本对象对指定下载的监听，下载任务继续。")
    public void unwatch(@易参数(name = "任务号") String id) { downloads.unwatch(Downloads.id(id)); }

    @易事件(slot = 7, name = "下载进度", description = "单位为字节，服务器未提供总长度时总字节数为 -1。")
    public void onProgress(Progress value) {
        progress = value;
        downloads.refresh();
    }

    @易事件(slot = 8, name = "下载完成", description = "成功时返回 ERT 可读的文件路径，取消与错误分开报告。")
    public void onComplete(Completed value) {
        completed = value;
        downloads.refresh();
    }

    boolean observing() { return !closed && (progress != null || completed != null); }

    void progress(String id, double bytes, double total) {
        Progress listener = progress;
        if (!closed && listener != null) listener.onProgress(id, bytes, total);
    }

    void complete(String id, String path, String error, boolean canceled) {
        Completed listener = completed;
        if (!closed && listener != null) listener.onComplete(id, path, error, canceled);
    }

    @易命令(slot = 9, name = "通知可用", description = "检查应用通知权限与本对象当前的渠道开关。")
    public boolean enabled(@应用上下文 Context app) { return Notices.enabled(app, channel); }

    @主线程 @易命令(slot = 10, name = "申请通知权限", fallible = true, description = "Android 13 及以上请求运行时授权，结果通过通知授权结果事件返回。")
    public void request(@当前活动 Activity activity) {
        String post = "android.permission.POST_NOTIFICATIONS";
        if (Build.VERSION.SDK_INT >= 33 && activity.checkSelfPermission(post) != PackageManager.PERMISSION_GRANTED) {
            EasyAndroid.requestPermissions(new String[]{post}, (names, grants) ->
                    permissionResult(grants.length != 0 && grants[0] == PackageManager.PERMISSION_GRANTED, grants.length == 0));
        } else {
            boolean granted = Notices.manager(activity).areNotificationsEnabled();
            new Handler(Looper.getMainLooper()).post(() -> permissionResult(granted, false));
        }
    }

    @易事件(slot = 11, name = "通知授权结果")
    public void onPermission(Permission value) { permission = value; }

    private void permissionResult(boolean granted, boolean canceled) {
        Permission listener = permission;
        if (!closed && listener != null) listener.onResult(granted, canceled);
    }

    @易命令(slot = 12, name = "创建通知渠道", fallible = true,
        description = "创建并选用该渠道。重要性从 1 到 4，已有渠道的提醒设置由用户控制。")
    public void createChannel(@应用上下文 Context app, @易参数(name = "标识") String key,
                              @易参数(name = "名称") String name, @易参数(name = "重要性", defaultValue = "3") int importance) {
        if (key.equals(Notices.SYNC)) throw new IllegalArgumentException("此标识保留给前台同步服务");
        Notices.channel(app, key, name, importance);
        channel = key;
    }

    @易命令(slot = 13, name = "发送通知", fallible = true, description = "编号为正整数，重复编号替换已有通知。")
    public void send(@应用上下文 Context app, @易参数(name = "编号") int id, @易参数(name = "标题") String title,
                     @易参数(name = "内容") String text) {
        Notices.send(app, channel, id, title, text, 0, -1);
    }

    @易命令(slot = 14, name = "发送进度通知", fallible = true, description = "进度上限为零表示进度未知。")
    public void progressNotice(@应用上下文 Context app, @易参数(name = "编号") int id, @易参数(name = "标题") String title,
                               @易参数(name = "内容") String text, @易参数(name = "当前进度") int value,
                               @易参数(name = "进度上限") int max) {
        if (max < 0) throw new IllegalArgumentException("进度上限不能为负");
        Notices.send(app, channel, id, title, text, value, max);
    }

    @易命令(slot = 15, name = "取消通知", fallible = true)
    public void dismiss(@应用上下文 Context app, @易参数(name = "编号") int id) { Notices.cancel(app, id); }

    @主线程 @易事件(slot = 16, name = "通知被点击", description = "注册时接收启动应用的通知编号，随后接收新点击。")
    public synchronized void onClick(Click value) {
        if (subscription != null) subscription.close();
        subscription = null;
        click = value;
        if (value == null || closed) return;
        subscription = EasyAndroid.observeIntent(this::clicked);
        Intent first = EasyAndroid.getActivity().getIntent();
        new Handler(Looper.getMainLooper()).post(() -> clicked(first));
    }

    private void clicked(Intent intent) {
        Click listener = click;
        if (closed || listener == null) return;
        int id = Notices.consumeClick(EasyAndroid.getContext(), intent);
        if (id > 0) listener.onClick(id);
    }

    @易命令(slot = 17, name = "定时通知", fallible = true,
        description = "交给系统安排本地通知，时间可能延后。编号为 1 至 65535，重复间隔至少 900 秒。")
    public void schedule(@应用上下文 Context app, @易参数(name = "编号") int id, @易参数(name = "标题") String title,
                         @易参数(name = "内容") String text, @易参数(name = "间隔秒数") int seconds,
                         @易参数(name = "重复", defaultValue = "false") boolean periodic) {
        ReminderJob.schedule(app, channel, id, title, text, seconds, periodic);
    }

    @易命令(slot = 18, name = "取消定时通知", fallible = true, description = "取消尚未执行的安排，不移除已送达的通知。")
    public void cancelReminder(@应用上下文 Context app, @易参数(name = "编号") int id) { ReminderJob.cancel(app, id); }

    @易命令(slot = 19, name = "是否有定时通知", fallible = true)
    public boolean scheduled(@应用上下文 Context app, @易参数(name = "编号") int id) { return ReminderJob.pending(app, id); }

    @主线程 @易命令(slot = 20, name = "启动前台同步", fallible = true,
        description = "从可见界面启动应用级数据同步服务，收到前台同步状态改变事件后执行自己的同步逻辑，完成后停止前台同步。")
    public void startSync(@当前活动 Activity activity, @易参数(name = "编号") int id,
                          @易参数(name = "标题") String title, @易参数(name = "内容") String text) {
        SyncService.start(activity, id, title, text, new SyncResult(this));
    }

    @主线程 @易命令(slot = 21, name = "更新前台进度", fallible = true)
    public void updateSync(@易参数(name = "内容") String text, @易参数(name = "当前进度") int current,
                           @易参数(name = "进度上限") int max) { SyncService.update(text, current, max); }

    @主线程 @易命令(slot = 22, name = "停止前台同步", fallible = true)
    public boolean stopSync(@应用上下文 Context app) { return app.stopService(new Intent(app, SyncService.class)); }

    @易事件(slot = 23, name = "前台同步状态改变")
    public void onSync(Sync value) { sync = value; }

    private static final class SyncResult extends ResultReceiver {
        private final WeakReference<AndroidService> target;

        SyncResult(AndroidService owner) {
            super(new Handler(Looper.getMainLooper()));
            target = new WeakReference<>(owner);
        }

        @Override protected void onReceiveResult(int result, Bundle data) {
            AndroidService owner = target.get();
            Sync listener = owner == null || owner.closed ? null : owner.sync;
            if (listener != null) listener.onChange(result == 1, data.getString("error", ""));
        }
    }

    @Override public synchronized void close() {
        closed = true;
        downloads.close();
        if (subscription != null) subscription.close();
        subscription = null;
        completed = null;
        progress = null;
        permission = null;
        click = null;
        sync = null;
    }
}
