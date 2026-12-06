package com.disc.direct;

import android.content.ComponentName;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

/** Quick Settings toggle only; it never starts audio playback. */
public final class DirectTileService extends TileService {
    public static final ComponentName COMPONENT = new ComponentName(
            "com.disc.direct", "com.disc.direct.DirectTileService");

    @Override
    public void onStartListening() {
        super.onStartListening();
        refreshTile();
    }

    @Override
    public void onTileAdded() {
        super.onTileAdded();
        refreshTile();
    }

    @Override
    public void onClick() {
        super.onClick();
        Intent toggle = new Intent(this, DirectService.class).setAction(DirectService.ACTION_TOGGLE);
        try {
            if (Build.VERSION.SDK_INT >= 26) startForegroundService(toggle);
            else startService(toggle);
        } catch (RuntimeException error) {
            // Background-start restrictions must not crash the SystemUI tile binding.
            Intent open = new Intent(this, MainActivity.class);
            open.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            open.putExtra(DirectService.EXTRA_OPEN_PAIRING, true);
            startActivity(open);
        }
        refreshTile();
    }

    private void refreshTile() {
        Tile tile = getQsTile();
        if (tile == null) return;
        DirectService service = DirectService.getInstance();
        String subtitle;
        if (service == null) {
            tile.setState(Tile.STATE_INACTIVE);
            subtitle = "未连接";
        } else if (!service.isP2pUsable()) {
            tile.setState(Tile.STATE_UNAVAILABLE);
            subtitle = "Wi-Fi Direct 不可用";
        } else if (service.isConnected()) {
            tile.setState(Tile.STATE_ACTIVE);
            subtitle = service.isReadyForPlayback() ? service.getPhoneIp() : "已连接，等待 IP";
        } else {
            tile.setState(Tile.STATE_INACTIVE);
            subtitle = "未连接";
        }
        tile.setLabel("DISC 直连");
        if (Build.VERSION.SDK_INT >= 29) tile.setSubtitle(subtitle);
        tile.setIcon(Icon.createWithResource(this, R.drawable.ic_direct));
        tile.updateTile();
    }
}
