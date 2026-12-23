package org.alongscode.system;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Set;
import java.util.WeakHashMap;

// Explicit, non-exported receiver on every API level. No public action string
// or runtime receiver permission is needed for app-private messages.
public final class AppBroadcast extends BroadcastReceiver {
    private static final Set<AndroidSystem> subscribers =
        Collections.newSetFromMap(new WeakHashMap<>());

    static void subscribe(AndroidSystem source, boolean enabled) {
        if (enabled) subscribers.add(source);
        else subscribers.remove(source);
    }

    @Override public void onReceive(Context context, Intent intent) {
        String name = intent.getStringExtra("name");
        if (name == null) return;
        String message = intent.getStringExtra("message");
        for (AndroidSystem source : new ArrayList<>(subscribers)) {
            source.deliverBroadcast(name, message == null ? "" : message);
        }
    }
}
