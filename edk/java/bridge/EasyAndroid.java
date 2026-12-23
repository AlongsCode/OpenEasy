package org.alongscode.openeasy;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.SparseArray;
import java.lang.ref.WeakReference;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

// The JNI methods stay on MainActivity. This base class only owns the host lifetime.
abstract class EasyActivity extends Activity {
    final SparseArray<EasyAndroid.ActivityResult> requests = new SparseArray<>();
    final ArrayList<EasyAndroid.Lifecycle> observers = new ArrayList<>();
    final ArrayList<EasyAndroid.IntentListener> intents = new ArrayList<>();
    EasyAndroid.PermissionResult permission;
    int permissionCode;

    @Override protected void onCreate(android.os.Bundle state) {
        super.onCreate(state);
        EasyAndroid.attach(this);
    }

    @Override protected void onDestroy() {
        EasyAndroid.detach(this);
        super.onDestroy();
    }

    @Override protected void onStart() {
        super.onStart();
        EasyAndroid.publish(this, EasyAndroid.Stage.START);
    }

    @Override protected void onResume() {
        super.onResume();
        EasyAndroid.publish(this, EasyAndroid.Stage.RESUME);
    }

    @Override protected void onPause() {
        EasyAndroid.publish(this, EasyAndroid.Stage.PAUSE);
        super.onPause();
    }

    @Override protected void onStop() {
        EasyAndroid.publish(this, EasyAndroid.Stage.STOP);
        super.onStop();
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        for (EasyAndroid.IntentListener listener : new ArrayList<>(intents))
            EasyAndroid.dispatch("newIntent", () -> listener.onIntent(intent));
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        EasyAndroid.ActivityResult callback = requests.get(code);
        if (callback == null) {
            super.onActivityResult(code, result, data);
            return;
        }
        requests.remove(code);
        EasyAndroid.dispatch("activityResult", () -> callback.onResult(result, data));
    }

    @Override public void onRequestPermissionsResult(int code, String[] names, int[] grants) {
        if (code != permissionCode || permission == null) {
            super.onRequestPermissionsResult(code, names, grants);
            return;
        }
        EasyAndroid.PermissionResult callback = permission;
        permission = null;
        EasyAndroid.dispatch("permissions", () -> callback.onResult(names, grants));
    }
}

/** Process services and the current OpenEasy host. Never keep an Activity in a library field. */
public final class EasyAndroid {
    private EasyAndroid() {}

    private static volatile Context application;
    private static volatile WeakReference<Activity> current = new WeakReference<>(null);
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static final ArrayList<UiTask<?>> pending = new ArrayList<>();
    private static int nextCode = 0x4000;

    static void attach(EasyActivity activity) {
        EasyActivity prior = (EasyActivity) current.get();
        if (prior != null) detach(prior);
        synchronized (EasyAndroid.class) {
            application = activity.getApplicationContext();
            current = new WeakReference<>(activity);
        }
    }

    static void detach(EasyActivity activity) {
        synchronized (EasyAndroid.class) {
            if (activity != current.get()) return;
            current.clear();
            for (UiTask<?> task : pending) task.cancelQueued();
            pending.clear();
        }
        // Never invoke SDK callbacks while holding the bridge lock.
        publish(activity, Stage.DESTROY);
        activity.observers.clear();
        activity.intents.clear();
        while (activity.requests.size() != 0) {
            ActivityResult callback = activity.requests.valueAt(0);
            activity.requests.removeAt(0);
            dispatch("cancel", () -> callback.onResult(Activity.RESULT_CANCELED, null));
        }
        PermissionResult callback = activity.permission;
        activity.permission = null;
        if (callback != null) {
            dispatch("cancelPermissions", () -> callback.onResult(new String[0], new int[0]));
        }
    }

    public static Context getContext() {
        Context app = application;
        if (app == null) throw new IllegalStateException("Android host is not attached");
        return app;
    }

    public static Activity getActivity() {
        Activity activity = current.get();
        if (activity == null || activity.isFinishing() || activity.isDestroyed())
            throw new IllegalStateException("No active OpenEasy Activity");
        return activity;
    }

    public enum Stage { START, RESUME, PAUSE, STOP, DESTROY }
    public interface Lifecycle { void onStage(Stage stage); }
    public interface IntentListener { void onIntent(Intent intent); }
    public interface ActivityResult { void onResult(int resultCode, Intent data); }
    public interface PermissionResult { void onResult(String[] names, int[] grants); }
    public interface Registration extends AutoCloseable { @Override void close(); }

    private static EasyActivity uiHost() {
        if (Looper.myLooper() != main.getLooper())
            throw new IllegalStateException("Use @主线程 for Activity operations");
        return (EasyActivity) getActivity();
    }

    static void dispatch(String method, Runnable callback) {
        try {
            callback.run();
        } catch (RuntimeException error) {
            report("EasyAndroid", method, error);
        }
    }

    static void publish(EasyActivity activity, Stage stage) {
        if (activity != current.get() && stage != Stage.DESTROY) return;
        for (Lifecycle observer : new ArrayList<>(activity.observers))
            dispatch("lifecycle", () -> observer.onStage(stage));
    }

    /** Observe future transitions of this Activity only. Closing unsubscribes. */
    public static Registration observe(Lifecycle observer) {
        return subscribe(uiHost().observers, observer);
    }

    /** Observe subsequent intents. Read Activity.getIntent() for the launch intent. */
    public static Registration observeIntent(IntentListener listener) {
        return subscribe(uiHost().intents, listener);
    }

    private static <T> Registration subscribe(ArrayList<T> listeners, T listener) {
        listeners.add(java.util.Objects.requireNonNull(listener));
        WeakReference<ArrayList<T>> owner = new WeakReference<>(listeners);
        return () -> {
            Runnable remove = () -> {
                ArrayList<T> value = owner.get();
                if (value != null) value.remove(listener);
            };
            if (Looper.myLooper() == main.getLooper()) remove.run();
            else main.post(remove);
        };
    }

    // Activity reserves the high 16 bits. Keep SDK requests away from low application IDs.
    private static int allocateCode(EasyActivity activity) {
        for (int i = 0; i < 0xc000; i++) {
            if (nextCode > 0xffff) nextCode = 0x4000;
            int code = nextCode++;
            if (activity.requests.get(code) == null && code != activity.permissionCode) return code;
        }
        throw new IllegalStateException("Too many pending Activity requests");
    }

    /** Run on the UI thread. The callback receives RESULT_CANCELED if the host is destroyed. */
    public static void launch(Intent intent, ActivityResult callback) {
        EasyActivity activity = uiHost();
        int code = allocateCode(activity);
        activity.requests.put(code, java.util.Objects.requireNonNull(callback));
        try {
            activity.startActivityForResult(intent, code);
        } catch (RuntimeException error) {
            activity.requests.remove(code);
            throw error;
        }
    }

    /** Run on the UI thread. Empty results indicate an interrupted request. */
    public static void requestPermissions(String[] names, PermissionResult callback) {
        EasyActivity activity = uiHost();
        if (activity.permission != null) throw new IllegalStateException("A permission dialog is already open");
        if (names.length == 0) throw new IllegalArgumentException("Missing permissions");
        activity.permissionCode = allocateCode(activity);
        activity.permission = java.util.Objects.requireNonNull(callback);
        try {
            activity.requestPermissions(names.clone(), activity.permissionCode);
        } catch (RuntimeException error) {
            activity.permission = null;
            throw error;
        }
    }

    @FunctionalInterface
    interface Command<T> {
        T call() throws Throwable;
    }

    private static final class UiTask<T> extends FutureTask<T> {
        final boolean binding;
        boolean started;

        UiTask(Command<T> command, boolean binding) {
            super(() -> {
                getActivity();
                try {
                    return command.call();
                } catch (Throwable error) {
                    throw new ExecutionException(error);
                }
            });
            this.binding = binding;
        }

        @Override public void run() {
            synchronized (EasyAndroid.class) {
                if (isCancelled()) return;
                started = true;
            }
            super.run();
        }

        boolean cancelQueued() {
            if (binding && started) return false;
            main.removeCallbacks(this);
            cancel(false);
            return true;
        }
    }

    static <T> T onUi(Command<T> command) throws Throwable {
        return onUi(command, false);
    }

    static <T> T onUiBinding(Command<T> command) throws Throwable {
        return onUi(command, true);
    }

    private static <T> T onUi(Command<T> command, boolean binding) throws Throwable {
        if (Looper.myLooper() == main.getLooper()) {
            getActivity();
            return command.call();
        }
        UiTask<T> task = new UiTask<>(command, binding);
        synchronized (EasyAndroid.class) {
            getActivity();
            if (!main.post(task)) throw new IllegalStateException("Main looper has stopped");
            pending.add(task);
        }
        boolean interrupted = false;
        try {
            try {
                return task.get(3, TimeUnit.SECONDS);
            } catch (TimeoutException | InterruptedException stop) {
                interrupted = stop instanceof InterruptedException;
                synchronized (EasyAndroid.class) {
                    if (task.cancelQueued()) throw stop;
                }
                // A listener setter already owns the registration. Only its actual
                // outcome can commit or roll back the matching native token.
                for (;;) {
                    try {
                        return task.get();
                    } catch (InterruptedException again) {
                        interrupted = true;
                    }
                }
            }
        } catch (ExecutionException e) {
            Throwable error = e.getCause();
            throw error instanceof ExecutionException ? error.getCause() : error;
        } finally {
            synchronized (EasyAndroid.class) {
                pending.remove(task);
            }
            if (interrupted) Thread.currentThread().interrupt();
        }
    }

    // ERT strings use standard UTF-8, JNI's modified UTF-8 would corrupt supplementary characters.
    static String text(byte[] data) {
        return new String(data, StandardCharsets.UTF_8);
    }

    static byte[] utf8(String text) {
        if (text == null) return null;
        if (text.indexOf(0) != -1) throw new IllegalArgumentException("Use byte[] for embedded NULs");
        return text.getBytes(StandardCharsets.UTF_8);
    }

    // Callbacks can originate on Android framework threads. Do not throw an
    // exception back into the sender for a string that ERT cannot represent.
    static byte[] eventText(String text) {
        return text == null ? null : text.getBytes(StandardCharsets.UTF_8);
    }

    private static void closeObject(Object value) {
        if (value instanceof AutoCloseable) {
            try {
                ((AutoCloseable) value).close();
            } catch (Throwable error) {
                report(value.getClass().getName(), "close", error);
            }
        }
    }

    // Called from attached native threads, whose FindClass would use Android's system loader.
    private static Class<?> lookup(String name) throws ClassNotFoundException {
        return Class.forName(name, false, EasyAndroid.class.getClassLoader());
    }

    private static void report(String owner, String method, Throwable error) {
        String label = owner + "." + method + " failed";
        Context app = application;
        if (app != null && (app.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0)
            Log.e("OpenEasy.JNI", label, error);
        else
            Log.e("OpenEasy.JNI", label + ": " + error.getClass().getName());
    }

    static int identity(Object value) {
        return System.identityHashCode(value);
    }

    static byte[] describe(Throwable error, boolean className) {
        if (className) return utf8(error.getClass().getName());
        String message = error.getMessage();
        return message == null ? null : utf8(message.replace("\0", "\\0"));
    }
}
