package org.alongscode.system;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.BatteryManager;
import android.os.Handler;
import android.os.Looper;
import org.alongscode.openeasy.EasyAndroid;

/** Framework subscriptions live only while the corresponding Easy event is bound. */
final class SystemSignals {
    private AndroidSystem.NetworkListener network;
    private AndroidSystem.BatteryListener battery;
    private AndroidSystem.SystemListener system;

    static NetworkCapabilities current(Context context) {
        ConnectivityManager cm = context.getSystemService(ConnectivityManager.class);
        Network active = cm.getActiveNetwork();
        return active == null ? null : cm.getNetworkCapabilities(active);
    }

    static String networkType(NetworkCapabilities caps) {
        if (caps == null) return "未连接";
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return "VPN";
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) return "WiFi";
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) return "移动网络";
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) return "以太网";
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_BLUETOOTH)) return "蓝牙";
        return "其他";
    }

    static boolean validated(NetworkCapabilities caps) {
        return caps != null && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
    }

    private final ConnectivityManager.NetworkCallback connectivity = new ConnectivityManager.NetworkCallback() {
        private Network active;
        private String type;
        private boolean valid;

        @Override public void onCapabilitiesChanged(Network id, NetworkCapabilities caps) {
            active = id;
            publish(caps);
        }

        @Override public void onLost(Network id) {
            if (id.equals(active)) {
                active = null;
                publish(null);
            }
        }

        private void publish(NetworkCapabilities caps) {
            String next = networkType(caps);
            boolean verified = validated(caps);
            if (!next.equals(type) || valid != verified) {
                type = next;
                valid = verified;
                if (network != null) network.changed(type, valid);
            }
        }
    };

    void onNetwork(AndroidSystem.NetworkListener value) {
        if ((network == null) != (value == null)) {
            ConnectivityManager cm = EasyAndroid.getContext().getSystemService(ConnectivityManager.class);
            if (value == null) cm.unregisterNetworkCallback(connectivity);
            else cm.registerDefaultNetworkCallback(connectivity, new Handler(Looper.getMainLooper()));
        }
        network = value;
    }

    private final BroadcastReceiver power = new BroadcastReceiver() {
        private int last = -2;
        private boolean plugged;

        @Override public void onReceive(Context context, Intent intent) {
            if (battery == null) return;
            int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
            int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 0);
            int percent = level >= 0 && scale > 0 ? Math.round(100f * level / scale) : -1;
            boolean charging = context.getSystemService(BatteryManager.class).isCharging();
            if (last != percent || plugged != charging) {
                last = percent;
                plugged = charging;
                battery.changed(percent, charging);
            }
        }
    };

    void onBattery(AndroidSystem.BatteryListener value) {
        if (value == null && battery != null) EasyAndroid.getContext().unregisterReceiver(power);
        else if (value != null && battery == null)
            EasyAndroid.getContext().registerReceiver(power, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        battery = value;
    }

    private final BroadcastReceiver changes = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            if (system != null) system.received(intent.getAction());
        }
    };

    void onSystem(AndroidSystem.SystemListener value) {
        if (value == null && system != null) EasyAndroid.getContext().unregisterReceiver(changes);
        else if (value != null && system == null) {
            // Only protected system actions. Application messages use AppBroadcast.
            IntentFilter filter = new IntentFilter();
            filter.addAction(Intent.ACTION_SCREEN_ON);
            filter.addAction(Intent.ACTION_SCREEN_OFF);
            filter.addAction(Intent.ACTION_TIME_CHANGED);
            filter.addAction(Intent.ACTION_TIMEZONE_CHANGED);
            filter.addAction(Intent.ACTION_AIRPLANE_MODE_CHANGED);
            filter.addAction(Intent.ACTION_POWER_CONNECTED);
            filter.addAction(Intent.ACTION_POWER_DISCONNECTED);
            EasyAndroid.getContext().registerReceiver(changes, filter);
        }
        system = value;
    }

    void stop() {
        onNetwork(null);
        onSystem(null);
        onBattery(null);
    }
}
