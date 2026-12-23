package org.alongscode.service;

import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.IBinder;
import android.os.ResultReceiver;
import android.os.Bundle;

/** One user-visible data sync per app. Android owns its lifecycle, not an Activity. */
public final class SyncService extends Service {
    private static SyncService running; // Service lifecycle and @主线程 methods share the main looper.
    private ResultReceiver listener;
    private int number;
    private String title;

    static void start(Context context, int id, String title, String text, ResultReceiver receiver) {
        if (running != null) throw new IllegalStateException("已有前台同步任务");
        Intent intent = new Intent(context, SyncService.class)
                .putExtra("id", Notices.checked(id)).putExtra("title", title).putExtra("text", text)
                .putExtra("listener", receiver);
        if (context.startForegroundService(intent) == null)
            throw new IllegalStateException("无法启动前台同步服务");
    }

    static void update(String text, int progress, int total) {
        SyncService service = running;
        if (service == null) throw new IllegalStateException("前台同步服务尚未启动");
        if (total < 0) throw new IllegalArgumentException("进度上限不能为负");
        service.startForeground(service.number, Notices.build(service, Notices.SYNC, service.number, service.title,
                text, progress, total, true));
    }

    private static void report(ResultReceiver receiver, boolean started, String error) {
        if (receiver == null) return;
        Bundle data = new Bundle();
        data.putString("error", error);
        receiver.send(started ? 1 : 0, data);
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null) {
            stopSelf();
            return START_NOT_STICKY;
        }
        ResultReceiver receiver = intent.getParcelableExtra("listener");
        if (running != null) {
            report(receiver, false, "已有前台同步任务");
            return START_NOT_STICKY;
        }
        number = intent.getIntExtra("id", 0);
        title = intent.getStringExtra("title");
        try {
            startForeground(number, Notices.build(this, Notices.SYNC, number, title,
                    intent.getStringExtra("text"), 0, 0, true));
            listener = receiver;
            running = this;
            report(receiver, true, "");
        } catch (RuntimeException error) {
            stopSelf();
            report(receiver, false, error.getMessage() == null ? "无法启动前台同步" : error.getMessage());
        }
        return START_NOT_STICKY;
    }

    @Override public void onTimeout(int startId, int type) {
        stopSelf();
        report(listener, false, "前台同步超出系统时限");
        listener = null;
    }

    @Override public void onDestroy() {
        if (running == this) running = null;
        report(listener, false, "");
        listener = null;
        super.onDestroy();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
