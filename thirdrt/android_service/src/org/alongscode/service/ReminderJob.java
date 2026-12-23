package org.alongscode.service;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.os.PersistableBundle;
import android.util.Log;
import java.util.concurrent.TimeUnit;

/** A scheduled notification can run before any activity or native runtime exists. */
public final class ReminderJob extends JobService {
    private static int key(int id) {
        if (Notices.checked(id) > 65535) throw new IllegalArgumentException("定时通知编号限 1 至 65535");
        return 0x4e500000 | id;
    }

    static void schedule(Context context, String channel, int id, String title, String text, int seconds, boolean repeat) {
        if (seconds < 1 || (repeat && seconds < 900))
            throw new IllegalArgumentException("间隔须为正数，重复间隔至少为 900 秒");
        if (!Notices.enabled(context, channel)) throw new IllegalStateException("请先启用通知权限及通知渠道");
        PersistableBundle params = new PersistableBundle();
        params.putInt("id", id);
        params.putString("channel", channel);
        params.putString("title", title);
        params.putString("text", text);
        JobInfo.Builder builder = new JobInfo.Builder(key(id), new ComponentName(context, ReminderJob.class))
                .setExtras(params);
        long delay = TimeUnit.SECONDS.toMillis(seconds);
        if (repeat) builder.setPeriodic(delay);
        else builder.setMinimumLatency(delay).setOverrideDeadline(delay + 30000);
        if (context.getSystemService(JobScheduler.class).schedule(builder.build()) != JobScheduler.RESULT_SUCCESS)
            throw new IllegalStateException("系统未接受定时通知");
    }

    static boolean pending(Context context, int id) {
        JobInfo job = context.getSystemService(JobScheduler.class).getPendingJob(key(id));
        return job != null && new ComponentName(context, ReminderJob.class).equals(job.getService());
    }

    static void cancel(Context context, int id) {
        if (pending(context, id)) context.getSystemService(JobScheduler.class).cancel(key(id));
    }

    @Override public boolean onStartJob(JobParameters job) {
        PersistableBundle params = job.getExtras();
        try {
            Notices.send(this, params.getString("channel"), params.getInt("id"),
                    params.getString("title"), params.getString("text"), 0, -1);
        } catch (RuntimeException error) {
            // Revoking notification access after scheduling should not crash a background process.
            Log.w("OpenEasy.Service", "Reminder not posted", error);
        }
        return false;
    }

    @Override public boolean onStopJob(JobParameters job) { return false; }
}
