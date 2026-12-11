// SPDX-License-Identifier: GPLv3-or-later
// Copyright (C) 2020 Jesse Chappell


package com.sonosaurus.sonobus;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.ComponentName;
import android.os.IBinder;
import android.app.Activity;

import android.content.res.Configuration;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.os.Looper;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.Environment;
import android.os.Build;
import android.view.*;
import android.graphics.*;
import java.util.*;
import java.io.*;

import  android.content.BroadcastReceiver;
import  android.content.IntentFilter;

import android.util.Log;
import java.lang.ref.WeakReference;



//==============================================================================
public class SonoBusActivity   extends Activity
{
    //==============================================================================
    private native void appNewIntent (Intent intent);
    private native void appOnResume();

    private final static String TAG = "SonoBus";
 
    SonoBusService sbService = null;
    private static WeakReference<SonoBusActivity> studioActivity = new WeakReference<>(null);
    private native void studioNotificationAction(int action, long value);
    private final Handler studioPermissionHandler = new Handler(Looper.getMainLooper());
    private static final int STUDIO_PERMISSION_REQUEST = 4931;
    private static final String PERMISSION_PREFS = "studio_permissions_v13";
    private boolean studioPermissionsInFlight = false;
    private boolean studioResumed = false;
    private int studioCancelledRequests = 0;
    private final Runnable studioPermissionPrompt = () -> requestStudioPermissions();

    private void scheduleStudioPermissions(long delay) {
        studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
        if (studioResumed && !studioPermissionsInFlight)
            studioPermissionHandler.postDelayed(studioPermissionPrompt, delay);
    }

    private void requestStudioPermissions() {
        if (isFinishing() || isDestroyed() || !studioResumed || studioPermissionsInFlight) return;
        // JUCE requests microphone access separately. Wait for its permission
        // dialog (or any other system dialog) to return focus to this window.
        if (!hasWindowFocus()) return;
        if (studioCancelledRequests >= 3) return;

        android.content.SharedPreferences prefs = getSharedPreferences(PERMISSION_PREFS, MODE_PRIVATE);
        ArrayList<String> missing = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 33) {
            missing.add(android.Manifest.permission.POST_NOTIFICATIONS);
            missing.add(android.Manifest.permission.READ_MEDIA_AUDIO);
        } else {
            missing.add(android.Manifest.permission.READ_EXTERNAL_STORAGE);
        }
        for (String permission : missing) {
            if (checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) continue;
            if (prefs.getBoolean(permission, false)) continue;
            studioPermissionsInFlight = true;
            try {
                // One dialog at a time, to keep notifications independent of
                // the microphone and audio-library permission groups.
                requestPermissions(new String[]{permission}, STUDIO_PERMISSION_REQUEST);
            } catch (RuntimeException e) {
                studioPermissionsInFlight = false;
                studioCancelledRequests++;
                Log.w(TAG, "Permission request failed: " + permission, e);
                if (studioCancelledRequests < 3) scheduleStudioPermissions(1500);
            }
            return;
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode != STUDIO_PERMISSION_REQUEST) return;
        studioPermissionsInFlight = false;
        if (permissions.length == 0 || results.length == 0) {
            // Android reports competing/cancelled requests with empty arrays.
            // Do not persist those as a user decision.
            studioCancelledRequests++;
        } else {
            android.content.SharedPreferences.Editor edit =
                    getSharedPreferences(PERMISSION_PREFS, MODE_PRIVATE).edit();
            for (int i = 0; i < Math.min(permissions.length, results.length); i++)
                edit.putBoolean(permissions[i], true);
            edit.apply();
            studioCancelledRequests = 0;
            if (sbService != null) sbService.refreshStudioNotification();
        }
        scheduleStudioPermissions(800);
    }

    private void showStudioPermissionStatus() {
        boolean mic = checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
        boolean notifications = Build.VERSION.SDK_INT < 33
                || checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED;
        String audioPermission = Build.VERSION.SDK_INT >= 33
                ? android.Manifest.permission.READ_MEDIA_AUDIO : android.Manifest.permission.READ_EXTERNAL_STORAGE;
        boolean audio = checkSelfPermission(audioPermission) == PackageManager.PERMISSION_GRANTED;
        new android.app.AlertDialog.Builder(this)
                .setTitle("Studio permissions")
                .setMessage("Microphone: " + (mic ? "Allowed" : "Not allowed")
                        + "\nNotifications: " + (notifications ? "Allowed" : "Not allowed")
                        + "\nMusic and audio: " + (audio ? "Allowed" : "Not allowed")
                        + "\n\nAndroid only shows permission dialogs for permissions that are not already granted. If a request is blocked by Android, use App settings.")
                .setPositiveButton("Request permissions", (dialog, which) -> {
                    studioCancelledRequests = 0;
                    // Allow a single fresh pass for each missing permission.
                    getSharedPreferences(PERMISSION_PREFS, MODE_PRIVATE).edit().clear().apply();
                    scheduleStudioPermissions(500);
                })
                .setNeutralButton("App settings", (dialog, which) -> {
                    Intent i = new Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:" + getPackageName()));
                    startActivity(i);
                })
                .setNegativeButton("Close", null).show();
    }

    static void dispatchStudioNotificationAction(int action) {
        dispatchStudioNotificationAction(action, 0);
    }

    static void dispatchStudioNotificationAction(int action, long value) {
        SonoBusActivity activity = studioActivity.get();
        if (activity != null && activity.cppCounterpartInstance != 0)
            activity.studioNotificationAction(action, value);
    }

    public final void showStudioAndroidSettings() {
        runOnUiThread(() -> {
            if (isFinishing()) return;
            String status = SonoBusService.promotionPermission(this);
            SonoBusService svc = sbService;
            String posted = svc == null ? "No active service" : svc.promotionStatus();
            String[] modes = {"Native call / Live Alerts (experimental)", "Compact icon controls",
                    "Standard Live Alerts (experimental)", "Standard notification (compatibility)"};
            new android.app.AlertDialog.Builder(this)
                    .setTitle("Studio notifications")
                    .setSingleChoiceItems(modes, SonoBusService.notificationMode(this), (dialog, which) -> {
                        getSharedPreferences(SonoBusService.PREFS, MODE_PRIVATE).edit()
                                .putInt(SonoBusService.NOTIFICATION_MODE, which).apply();
                        if (sbService != null) sbService.refreshStudioNotification();
                        dialog.dismiss();
                    })
                    .setNeutralButton("Live Alerts settings", (dialog, which) -> {
                        try {
                            Intent i = new Intent("android.settings.APP_NOTIFICATION_PROMOTION_SETTINGS");
                            i.putExtra(android.provider.Settings.EXTRA_APP_PACKAGE, getPackageName());
                            startActivity(i);
                        } catch (Exception e) {
                            Intent i = new Intent(android.provider.Settings.ACTION_APP_NOTIFICATION_SETTINGS);
                            i.putExtra(android.provider.Settings.EXTRA_APP_PACKAGE, getPackageName());
                            startActivity(i);
                        }
                    })
                    .setPositiveButton("Status", (dialog, which) -> new android.app.AlertDialog.Builder(this)
                            .setTitle("Live Alerts status")
                            .setMessage("Permission: " + status + "\nNotification: " + posted
                                    + "\n\nColorOS may apply additional rules. Compact icon controls cannot be promoted.")
                            .setPositiveButton("OK", null).show())
                    .setNegativeButton("Permissions", (dialog, which) ->
                            studioPermissionHandler.postDelayed(this::showStudioPermissionStatus, 350))
                    .show();
        });
    }

    public final void updateStudioMedia(String name, boolean playing, long positionMs, long durationMs) {
        if (sbService != null) {
            try { sbService.updateStudioMedia(name, playing, positionMs, durationMs); }
            catch (RuntimeException e) { Log.w(TAG, "Media update failed", e); }
        }
    }

    public final void updateStudioNotification(String group, int peers, boolean muted, boolean deafened, long elapsedMs) {
        if (sbService != null) {
            try { sbService.updateStudioState(group, peers, muted, deafened, elapsedMs); }
            catch (RuntimeException e) { Log.w(TAG, "Notification update failed", e); }
        }
    }

    @Override
    protected void onPostResume() {
        super.onPostResume();
        studioResumed = true;
        scheduleStudioPermissions(900);
    }

    @Override
    protected void onPause() {
        studioResumed = false;
        studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) scheduleStudioPermissions(900);
        else studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
    }

    //==============================================================================
    private native void constructNativeClass();
    private native void destroyNativeClass();

    private long cppCounterpartInstance;

    private boolean inForeground = true;

    @Override
    public final void onCreate (Bundle savedInstanceState)
    {
        super.onCreate (savedInstanceState);

        // call the native C++ class constructor
        constructNativeClass();
        studioActivity = new WeakReference<>(this);
        // Reset the experimental default once on migration, not on every launch.
        android.content.SharedPreferences prefs = getSharedPreferences("studio_android", MODE_PRIVATE);
        if (!prefs.getBoolean("compatibility_migration_12", false)) {
            prefs.edit().putInt("notification_mode", 3)
                    .putBoolean("compatibility_migration_12", true).apply();
        }
        
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            Window window = getWindow();
            window.addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
            window.setNavigationBarColor(Color.BLACK);
        }
    }

    

    @Override
    protected final void onDestroy()
    {
        if (BuildConfig.DEBUG) Log.d(TAG, "onDestroy");

        // call the native C++ class destructor
        studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
        if (studioActivity.get() == this) studioActivity.clear();
        destroyNativeClass();

        super.onDestroy();

        if (sbService != null) {
            // Detach the service connection.
            unbindService(mConnection);
        }

    }


    private ServiceConnection mConnection = new ServiceConnection() {
       @Override
       public void onServiceConnected(ComponentName componentName, IBinder iBinder) {
               SonoBusService.MyBinder myBinder = (SonoBusService.MyBinder) iBinder;
               sbService = myBinder.getService();
               if (BuildConfig.DEBUG) Log.v(TAG, "Got SonoBusService Connection");
               // now you have the instance of service.
        }

        @Override
        public void onServiceDisconnected(ComponentName componentName) {
           sbService = null;
        }
    };


    private final void startSonoBusService()
    {
    	startService(new Intent(this, SonoBusService.class));
    	// bind to the service.
    	bindService(new Intent(this, SonoBusService.class), mConnection, Context.BIND_AUTO_CREATE);
	}
	
    @Override
       protected final void onStart()
       {
           super.onStart();

           // do this here to prevent issues starting service in background
           if (sbService == null) {
               int any_delay_in_ms = 1000; //1 Second delay
               new Handler(Looper.getMainLooper()).postDelayed(() -> {
                   startSonoBusService();
               }, any_delay_in_ms);
           }
       }


    public final void setForegroundServiceActive(boolean flag) 
    {
        if (sbService != null) {
            sbService.makeForegroundActive(flag);
        }
    }


    @Override
    protected void onNewIntent (Intent intent)
    {
        super.onNewIntent(intent);
        setIntent(intent);

        appNewIntent (intent);
    }
}
