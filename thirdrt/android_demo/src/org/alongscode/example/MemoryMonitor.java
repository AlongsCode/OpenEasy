package org.alongscode.example;

import android.content.Context;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import org.alongscode.edk.*;

@易支持库(id = "android_memory", guid = "91ab60b3c4a74c6985341acd35f151b8",
    name = "安卓内存监测库", major = 1, minor = 0,
    description = "定时读取 Android 系统的可用内存和总内存，单位为 MiB。")
@易类型(slot = 0, name = "内存监视器")
public final class MemoryMonitor implements AutoCloseable {
    public interface Listener {
        void sampled(@易参数(name = "可用内存") int available, @易参数(name = "总内存") int total);
    }

    private Listener listener;
    private int interval = 1000;
    private String title = "";
    private MemoryReader reader;
    private ScheduledExecutorService worker;

    @易属性(slot = 0, name = "采样间隔", description = "采样间隔，单位毫秒，最小为 250。")
    public synchronized int getInterval() { return interval; }

    @易属性(slot = 1, name = "采样间隔")
    public synchronized void setInterval(@易参数(name = "毫秒") int ms) {
        int next = Math.max(250, ms);
        if (interval == next) return;
        interval = next;
        if (worker != null) {
            stop();
            schedule();
        }
    }

    @易事件(slot = 2, name = "内存更新")
    public synchronized void setListener(Listener value) { listener = value; }

    @易命令(slot = 3, name = "启动")
    public synchronized void start(@应用上下文 Context context) {
        if (worker != null) return;
        if (reader == null) {
            reader = new MemoryReader(context);
            int id = context.getResources().getIdentifier("oe_memory_title", "string", context.getPackageName());
            title = context.getString(id);
        }
        schedule();
    }

    private void schedule() {
        ScheduledExecutorService source = Executors.newSingleThreadScheduledExecutor();
        worker = source;
        source.scheduleWithFixedDelay(() -> {
            android.app.ActivityManager.MemoryInfo info = reader.read();
            synchronized (this) {
                if (source == worker && listener != null)
                    listener.sampled((int)(info.availMem >> 20), (int)(info.totalMem >> 20));
            }
        }, 0, interval, TimeUnit.MILLISECONDS);
    }

    @易命令(slot = 4, name = "停止")
    public synchronized void stop() {
        if (worker != null) worker.shutdownNow();
        worker = null;
    }

    @易属性(slot = 5, name = "监测中")
    public synchronized boolean isRunning() { return worker != null; }

    @易属性(slot = 6, name = "标题")
    public synchronized String getTitle() { return title; }

    @Override public synchronized void close() {
        stop();
        listener = null;
    }
}
