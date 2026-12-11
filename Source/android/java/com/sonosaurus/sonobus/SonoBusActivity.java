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
    private boolean studioNotificationPermissionAsked = false;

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
            String[] modes = {"Native call / Live Alerts", "Compact icon controls", "Standard Live Alerts"};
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
                    .setNegativeButton("Close", null)
                    .show();
        });
    }

    public final void updateStudioMedia(String name, boolean playing, long positionMs, long durationMs) {
        if (sbService != null)
            sbService.updateStudioMedia(name, playing, positionMs, durationMs);
    }

    public final void updateStudioNotification(String group, int peers, boolean muted, boolean deafened, long elapsedMs) {
        if (sbService != null)
            sbService.updateStudioState(group, peers, muted, deafened, elapsedMs);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && Build.VERSION.SDK_INT >= 33 && !studioNotificationPermissionAsked
                && checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
                && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            studioNotificationPermissionAsked = true;
            new Handler(Looper.getMainLooper()).post(() -> {
                if (!isFinishing() && hasWindowFocus())
                    requestPermissions(new String[]{android.Manifest.permission.POST_NOTIFICATIONS}, 4931);
            });
        }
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
