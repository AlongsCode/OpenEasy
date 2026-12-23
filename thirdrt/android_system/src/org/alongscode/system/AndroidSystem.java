package org.alongscode.system;

import android.Manifest;
import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.provider.Settings;
import android.view.WindowManager;
import android.widget.Toast;
import java.io.IOException;
import java.lang.ref.WeakReference;
import java.util.LinkedHashSet;
import java.util.List;
import org.alongscode.edk.*;
import org.alongscode.openeasy.EasyAndroid;

@易支持库(id = "android_system", guid = "be74acdeb92349ceb85e300bdbb4dfa5",
    permissions = {Manifest.permission.ACCESS_NETWORK_STATE, Manifest.permission.VIBRATE},
    name = "安卓系统支持库", description = "应用与设备信息、运行权限、生命周期、系统事件、剪贴板和应用间分享。")
@易类型(slot = 0, name = "安卓系统", description = "需持续接收事件时，请保留此对象。")
public final class AndroidSystem implements AutoCloseable {
    public interface PermissionListener {
        void result(@易参数(name = "权限名") String permission, @易参数(name = "已授权") boolean granted,
                    @易参数(name = "取消") boolean cancelled);
    }

    public interface LifecycleListener {
        void changed(@易参数(name = "阶段") String stage);
    }

    public interface NetworkListener {
        void changed(@易参数(name = "网络类型") String type, @易参数(name = "已验证") boolean validated);
    }

    public interface BatteryListener {
        void changed(@易参数(name = "电量") int level, @易参数(name = "充电中") boolean charging);
    }

    public interface BroadcastListener {
        void received(@易参数(name = "名称") String name, @易参数(name = "内容") String message);
    }

    public interface SystemListener {
        void received(@易参数(name = "动作") String action);
    }

    public interface ShareListener {
        void received(@易参数(name = "文本") String text, @易参数(name = "文件地址") String file,
                      @易参数(name = "媒体类型") String mime);
    }

    private static final Handler main = new Handler(Looper.getMainLooper());
    private final SystemSignals signals = new SystemSignals();
    private EasyAndroid.Registration lifetime;
    private EasyAndroid.Registration intents;
    private PermissionListener permission;
    private LifecycleListener lifecycle;
    private BroadcastListener broadcast;
    private ShareListener incoming;
    private WeakReference<Intent> lastShare = new WeakReference<>(null);
    private volatile boolean closed;

    @易命令(slot = 0, name = "取包名")
    public String packageName(@应用上下文 Context context) { return context.getPackageName(); }

    @易命令(slot = 1, name = "取应用名称")
    public String name(@应用上下文 Context context) {
        return context.getApplicationInfo().loadLabel(context.getPackageManager()).toString();
    }

    @易命令(slot = 2, name = "取版本号", description = "应用版本名称 versionName。")
    public String version(@应用上下文 Context context) throws PackageManager.NameNotFoundException {
        return context.getPackageManager().getPackageInfo(context.getPackageName(), 0).versionName;
    }

    @易命令(slot = 3, name = "取版本代码")
    public long versionCode(@应用上下文 Context context) throws PackageManager.NameNotFoundException {
        return context.getPackageManager().getPackageInfo(context.getPackageName(), 0).getLongVersionCode();
    }

    @易命令(slot = 4, name = "取系统版本")
    public String release() { return Build.VERSION.RELEASE; }

    @易命令(slot = 5, name = "取系统API级别")
    public int sdk() { return Build.VERSION.SDK_INT; }

    @易命令(slot = 6, name = "取设备型号")
    public String model() { return Build.MODEL; }

    @易命令(slot = 7, name = "取设备厂商")
    public String manufacturer() { return Build.MANUFACTURER; }

    @主线程 @易命令(slot = 8, name = "取屏幕宽度", description = "活动显示区域的宽度，单位为像素。")
    public int width(@当前活动 Activity activity) { return activity.getResources().getDisplayMetrics().widthPixels; }

    @主线程 @易命令(slot = 9, name = "取屏幕高度", description = "活动显示区域的高度，单位为像素。")
    public int height(@当前活动 Activity activity) { return activity.getResources().getDisplayMetrics().heightPixels; }

    @主线程 @易命令(slot = 10, name = "取屏幕密度", description = "一个 dp 对应的像素数。")
    public double density(@当前活动 Activity activity) { return activity.getResources().getDisplayMetrics().density; }

    @易命令(slot = 11, name = "检查权限", description = "传入完整权限名，如 android.permission.CAMERA。")
    public boolean granted(@应用上下文 Context context, @易参数(name = "权限名") String name) {
        return context.checkSelfPermission(name) == PackageManager.PERMISSION_GRANTED;
    }

    @主线程 @易命令(slot = 12, name = "申请权限", fallible = true,
        description = "申请应用清单已声明的运行时权限。结果通过权限申请完成事件返回。")
    public void request(@当前活动 Activity activity, @易参数(name = "权限名") String name) {
        if (name == null || name.trim().isEmpty()) throw new IllegalArgumentException("请指定权限名");
        if (granted(activity, name)) {
            main.post(() -> permissionResult(name, true, false));
            return;
        }
        EasyAndroid.requestPermissions(new String[]{name}, (names, grants) -> {
            boolean cancelled = grants.length == 0 || names.length == 0;
            permissionResult(name, !cancelled && grants[0] == PackageManager.PERMISSION_GRANTED, cancelled);
        });
    }

    private void permissionResult(String name, boolean granted, boolean cancelled) {
        if (!closed && permission != null) permission.result(name, granted, cancelled);
    }

    @主线程 @易事件(slot = 13, name = "权限申请完成", description = "系统未返回授权结果时取消为真。")
    public void onPermission(PermissionListener value) { permission = value; }

    @主线程 @易命令(slot = 14, name = "需要说明权限", description = "系统是否建议在再次申请前向用户说明用途。")
    public boolean shouldExplain(@当前活动 Activity activity, @易参数(name = "权限名") String name) {
        return activity.shouldShowRequestPermissionRationale(name);
    }

    @主线程 @易命令(slot = 15, name = "打开应用设置", fallible = true)
    public void settings(@当前活动 Activity activity) {
        activity.startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
            Uri.fromParts("package", activity.getPackageName(), null)));
    }

    @主线程 @易命令(slot = 16, name = "打开网址", fallible = true)
    public void browse(@当前活动 Activity activity, @易参数(name = "网址") String url) {
        Uri uri = Uri.parse(url).normalizeScheme();
        if (!("http".equals(uri.getScheme()) || "https".equals(uri.getScheme()))
                || uri.getHost() == null || uri.getHost().isEmpty())
            throw new IllegalArgumentException("请输入完整的 HTTP 或 HTTPS 网址");
        activity.startActivity(new Intent(Intent.ACTION_VIEW, uri).addCategory(Intent.CATEGORY_BROWSABLE));
    }

    @主线程 @易命令(slot = 17, name = "打开应用", fallible = true,
        description = "按包名启动已有入口的应用，可额外传递一个文本参数。系统可能要求在清单 queries 中列出此包。")
    public void launch(@当前活动 Activity activity, @易参数(name = "包名") String id,
                       @易参数(name = "参数名", defaultValue = "") String key,
                       @易参数(name = "参数值", defaultValue = "") String value) {
        Intent intent = activity.getPackageManager().getLaunchIntentForPackage(id);
        if (intent == null) throw new IllegalArgumentException("应用不可见或没有启动入口");
        if (key != null && !key.isEmpty()) intent.putExtra(key, value);
        activity.startActivity(intent);
    }

    @主线程 @易命令(slot = 18, name = "取启动参数", description = "读取最近一次启动意图中的文本参数。")
    public String extra(@当前活动 Activity activity, @易参数(name = "参数名") String key) {
        Intent intent = activity.getIntent();
        return intent == null ? "" : empty(intent.getStringExtra(key));
    }

    @主线程 @易命令(slot = 19, name = "取启动地址", description = "读取最近一次启动意图的 URI。")
    public String address(@当前活动 Activity activity) {
        Intent intent = activity.getIntent();
        return intent == null ? "" : empty(intent.getDataString());
    }

    @主线程 @易事件(slot = 20, name = "活动状态改变", description = "活动阶段包括启动、恢复、暂停、停止、销毁。")
    public void onLifecycle(LifecycleListener value) {
        if (value != null) watch();
        lifecycle = value;
    }

    @主线程 @易命令(slot = 21, name = "短提示")
    public void toast(@应用上下文 Context context, @易参数(name = "文本") String text) {
        Toast.makeText(context, text, Toast.LENGTH_SHORT).show();
    }

    @易命令(slot = 22, name = "振动", fallible = true, description = "设备无振动器时返回假。")
    public boolean vibrate(@应用上下文 Context context, @易参数(name = "毫秒", defaultValue = "100") int ms) {
        if (ms <= 0) throw new IllegalArgumentException("振动时长应大于零");
        Vibrator vibrator = context.getSystemService(Vibrator.class);
        if (vibrator == null || !vibrator.hasVibrator()) return false;
        vibrator.vibrate(VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE));
        return true;
    }

    @主线程 @易命令(slot = 23, name = "保持屏幕常亮")
    public void keepScreenOn(@当前活动 Activity activity, @易参数(name = "开启") boolean on) {
        if (on) activity.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else activity.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    @主线程 @易命令(slot = 24, name = "取剪贴板文本", description = "只读取文本，应用不可访问剪贴板时返回空文本。")
    public String readClipboard(@当前活动 Activity activity) {
        ClipData data = activity.getSystemService(ClipboardManager.class).getPrimaryClip();
        if (data == null || data.getItemCount() == 0) return "";
        CharSequence text = data.getItemAt(0).getText();
        return text == null ? "" : text.toString();
    }

    @主线程 @易命令(slot = 25, name = "置剪贴板文本", fallible = true)
    public void setClipboard(@当前活动 Activity activity, @易参数(name = "文本") String text) {
        activity.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("", text));
    }

    @主线程 @易命令(slot = 26, name = "清空剪贴板", fallible = true)
    public void clearClipboard(@当前活动 Activity activity) {
        activity.getSystemService(ClipboardManager.class).clearPrimaryClip();
    }

    @易命令(slot = 27, name = "取网络类型", description = "当前默认网络，如 WiFi、移动网络、VPN 或未连接。")
    public String network(@应用上下文 Context context) {
        return SystemSignals.networkType(SystemSignals.current(context));
    }

    @易命令(slot = 28, name = "网络已验证", description = "系统是否已验证默认网络可访问互联网。")
    public boolean valid(@应用上下文 Context context) {
        return SystemSignals.validated(SystemSignals.current(context));
    }

    @主线程 @易事件(slot = 29, name = "网络改变", description = "默认网络类型或联网验证状态变化时通知。")
    public void onNetwork(NetworkListener value) {
        if (value != null) watch();
        signals.onNetwork(value);
    }

    @易命令(slot = 30, name = "取电量", description = "返回电池电量百分比。无法读取时返回 -1。")
    public int battery(@应用上下文 Context context) {
        int n = context.getSystemService(BatteryManager.class).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
        return n >= 0 && n <= 100 ? n : -1;
    }

    @易命令(slot = 31, name = "正在充电")
    public boolean charging(@应用上下文 Context context) {
        return context.getSystemService(BatteryManager.class).isCharging();
    }

    @主线程 @易事件(slot = 32, name = "电量改变")
    public void onBattery(BatteryListener value) {
        if (value != null) watch();
        signals.onBattery(value);
    }

    @易命令(slot = 33, name = "发送应用广播", fallible = true, description = "仅在当前应用内发送文本消息。")
    public void sendBroadcast(@应用上下文 Context context, @易参数(name = "名称") String name,
                              @易参数(name = "内容", defaultValue = "") String message) {
        if (name == null || name.isEmpty()) throw new IllegalArgumentException("请输入广播名称");
        context.sendBroadcast(new Intent(context, AppBroadcast.class)
            .putExtra("name", name).putExtra("message", message));
    }

    @主线程 @易事件(slot = 34, name = "收到应用广播")
    public void onBroadcast(BroadcastListener value) {
        if (value != null) watch();
        AppBroadcast.subscribe(this, value != null);
        broadcast = value;
    }

    void deliverBroadcast(String name, String message) {
        if (!closed && broadcast != null) broadcast.received(name, message);
    }

    @主线程 @易事件(slot = 35, name = "收到系统广播", description = "接收屏幕、电源、时间、时区、飞行模式的系统广播动作名。")
    public void onSystem(SystemListener value) {
        if (value != null) watch();
        signals.onSystem(value);
    }

    @易命令(slot = 36, name = "分享文本", fallible = true, description = "打开系统分享面板。")
    public void shareText(@应用上下文 Context context, @易参数(name = "文本") String text) {
        ShareProvider.launch(context, new Intent(Intent.ACTION_SEND)
            .setType("text/plain").putExtra(Intent.EXTRA_TEXT, text), true);
    }

    @易命令(slot = 37, name = "分享图片", fallible = true, description = "分享图片的 content 地址或应用目录中的文件。")
    public void shareImage(@应用上下文 Context context, @易参数(name = "图片地址") String path) throws IOException {
        ShareProvider.send(context, path, "", true, true);
    }

    @易命令(slot = 38, name = "分享文件", fallible = true, description = "分享系统文档或应用文件。省略媒体类型时按来源推断。")
    public void shareFile(@应用上下文 Context context, @易参数(name = "文件地址") String path,
                          @易参数(name = "媒体类型", defaultValue = "") String type) throws IOException {
        ShareProvider.send(context, path, empty(type), false, true);
    }

    @易命令(slot = 39, name = "打开文件", fallible = true, description = "请系统使用匹配的应用以只读方式打开文件。")
    public void openFile(@应用上下文 Context context, @易参数(name = "文件地址") String path,
                         @易参数(name = "媒体类型", defaultValue = "") String type) throws IOException {
        ShareProvider.send(context, path, empty(type), false, false);
    }

    @主线程 @易事件(slot = 40, name = "收到分享",
        description = "宿主需在清单声明 SEND 或 SEND_MULTIPLE。多个文件逐个回调，只接受 content 地址。")
    public void onShare(ShareListener value) {
        if (value != null) watch();
        if (value == null && intents != null) {
            intents.close();
            intents = null;
        }
        incoming = value;
        if (value != null && intents == null) {
            intents = EasyAndroid.observeIntent(this::receive);
            receive(EasyAndroid.getActivity().getIntent());
        }
    }

    private static String empty(String value) { return value == null ? "" : value; }

    private static void collect(LinkedHashSet<String> files, Object value) {
        if (value instanceof Uri) {
            Uri uri = (Uri) value;
            if ("content".equals(uri.getScheme()) && uri.getAuthority() != null)
                files.add(uri.toString());
        }
    }

    private void receive(Intent intent) {
        ShareListener sink = incoming;
        if (closed || sink == null || intent == null || lastShare.get() == intent) return;
        boolean multiple = Intent.ACTION_SEND_MULTIPLE.equals(intent.getAction());
        if (!multiple && !Intent.ACTION_SEND.equals(intent.getAction())) return;
        lastShare = new WeakReference<>(intent);
        String text;
        String type = empty(intent.getType());
        LinkedHashSet<String> files = new LinkedHashSet<>();
        try {
            CharSequence extra = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
            text = extra == null ? "" : extra.toString();
            if (multiple) {
                List<?> streams = intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
                if (streams != null) for (Object uri : streams) collect(files, uri);
            } else collect(files, intent.getParcelableExtra(Intent.EXTRA_STREAM));
            ClipData clip = intent.getClipData();
            if (clip != null) {
                for (int i = 0; i < clip.getItemCount(); i++) {
                    ClipData.Item item = clip.getItemAt(i);
                    collect(files, item.getUri());
                    if (text.isEmpty() && item.getText() != null) text = item.getText().toString();
                }
            }
        } catch (RuntimeException malformed) {
            // An external sender can supply an invalid Parcelable. Ignore the request.
            return;
        }
        if (files.isEmpty() && !text.isEmpty()) sink.received(text, "", type);
        for (String file : files) sink.received(text, file, type);
    }

    // Listener installation and removal belong to the activity's main looper.
    private void watch() {
        if (closed) throw new IllegalStateException("系统对象已释放");
        if (lifetime == null) lifetime = EasyAndroid.observe(stage -> {
            try {
                if (!closed && lifecycle != null) lifecycle.changed(stageName(stage));
            } finally {
                if (stage == EasyAndroid.Stage.DESTROY) unsubscribe();
            }
        });
    }

    private static String stageName(EasyAndroid.Stage stage) {
        switch (stage) {
            case START: return "启动";
            case RESUME: return "恢复";
            case PAUSE: return "暂停";
            case STOP: return "停止";
            case DESTROY: return "销毁";
            default: return stage.name();
        }
    }

    private void unsubscribe() {
        if (intents != null) intents.close();
        if (lifetime != null) lifetime.close();
        intents = null;
        lifetime = null;
        incoming = null;
        lifecycle = null;
        broadcast = null;
        AppBroadcast.subscribe(this, false);
        signals.stop();
    }

    @Override public void close() {
        closed = true;
        Runnable release = () -> {
            unsubscribe();
            permission = null;
        };
        if (Looper.myLooper() == main.getLooper()) release.run();
        else main.post(release);
    }
}
