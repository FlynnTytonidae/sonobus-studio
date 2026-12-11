package com.sonosaurus.sonobus;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;
import android.graphics.drawable.Icon;
import android.os.Handler;
import android.os.Looper;

public class StudioDeafenTile extends TileService {
    @Override public void onStartListening() { super.onStartListening(); refresh(); }
    @Override public void onClick() {
        super.onClick();
        SonoBusService service = SonoBusService.current();
        if (service != null && service.hasActiveGroup()) {
            service.tileAction(2);
            new Handler(Looper.getMainLooper()).postDelayed(this::refresh, 350);
        }
    }
    private void refresh() {
        Tile tile = getQsTile();
        if (tile == null) return;
        SonoBusService service = SonoBusService.current();
        boolean active = service != null && service.hasActiveGroup();
        boolean muted = active && service.isDeafened();
        tile.setLabel("SonoBus Deafen");
        tile.setIcon(Icon.createWithResource(this, muted ? R.drawable.studio_hear_off : R.drawable.studio_hear));
        tile.setState(!active ? Tile.STATE_UNAVAILABLE : muted ? Tile.STATE_ACTIVE : Tile.STATE_INACTIVE);
        tile.updateTile();
    }
}
