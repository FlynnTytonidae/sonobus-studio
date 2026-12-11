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
    private boolean studioPermissionsInFlight = false;
    private final Runnable studioPermissionPrompt = () -> requestStudioPermissions(false);

    private void requestStudioPermissions(boolean explicit) {
        if (isFinishing() || isDestroyed() || !hasWindowFocus() || studioPermissionsInFlight) return;
        android.content.SharedPreferences prefs = getSharedPreferences("studio_android", MODE_PRIVATE);
        ArrayList<String> missing = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 33) {
            if (checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
                    && (explicit || !prefs.getBoolean("asked_notifications", false)))
                missing.add(android.Manifest.permission.POST_NOTIFICATIONS);
            if (checkSelfPermission(android.Manifest.permission.READ_MEDIA_AUDIO) != PackageManager.PERMISSION_GRANTED
                    && (explicit || !prefs.getBoolean("asked_audio_library", false)))
                missing.add(android.Manifest.permission.READ_MEDIA_AUDIO);
        } else if (checkSelfPermission(android.Manifest.permission.READ_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED
                && (explicit || !prefs.getBoolean("asked_audio_library", false))) {
            missing.add(android.Manifest.permission.READ_EXTERNAL_STORAGE);
        }
        // JUCE owns the initial microphone request and its audio-device callback.
        // Don't race it with a second RECORD_AUDIO request.
        if (missing.isEmpty()) return;
        android.content.SharedPreferences.Editor edit = prefs.edit();
        for (String permission : missing) {
            if (android.Manifest.permission.POST_NOTIFICATIONS.equals(permission))
                edit.putBoolean("asked_notifications", true);
            else edit.putBoolean("asked_audio_library", true);
        }
        studioPermissionsInFlight = true;
        try {
            requestPermissions(missing.toArray(new String[0]), STUDIO_PERMISSION_REQUEST);
            edit.apply();
        } catch (RuntimeException e) {
            studioPermissionsInFlight = false;
            Log.w(TAG, "Permission request could not be shown", e);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode == STUDIO_PERMISSION_REQUEST) {
            studioPermissionsInFlight = false;
            if (sbService != null) sbService.refreshStudioNotification();
        }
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
                            studioPermissionHandler.postDelayed(() -> requestStudioPermissions(true), 350))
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
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
        if (hasFocus && !studioPermissionsInFlight)
            studioPermissionHandler.postDelayed(studioPermissionPrompt, 1200);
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
