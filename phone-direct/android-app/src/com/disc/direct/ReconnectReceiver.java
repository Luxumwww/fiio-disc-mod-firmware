package com.disc.direct;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

public final class ReconnectReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        String action = intent.getAction();
        if (!Intent.ACTION_BOOT_COMPLETED.equals(action)
                && !Intent.ACTION_MY_PACKAGE_REPLACED.equals(action)) return;
        if (!DirectService.shouldReconnect(context)) return;
        try {
            context.startForegroundService(new Intent(context, DirectService.class));
        } catch (IllegalStateException | SecurityException error) {
            Log.w("DISC-Direct", "后台服务暂未获准启动", error);
        }
    }
}
