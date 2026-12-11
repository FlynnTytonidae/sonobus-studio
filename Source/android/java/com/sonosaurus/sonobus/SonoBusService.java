// SPDX-License-Identifier: GPLv3-or-later
// Copyright (C) 2020 Jesse Chappell

package com.sonosaurus.sonobus;

import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Notification;
import android.app.Service;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.IBinder;
import android.os.Binder;
import androidx.annotation.Nullable;
import androidx.core.app.NotificationCompat;

import android.util.Log;

public class SonoBusService extends Service {

     private final static String TAG = "SonoBus";
    private final static String FOREGROUND_CHANNEL_ID = "foreground_audio_sonobus";
    private NotificationManager mNotificationManager;
    private boolean studioForeground = false;
    private String studioGroup = "";
    private int studioPeers = 0;
    private boolean studioMuted = false, studioDeafened = false;
    private long studioSessionStart = 0;
    private static final String STUDIO_ACTION = "com.sonosaurus.sonobus.studio.NOTIFICATION_ACTION";
    private static final int STUDIO_NOTIFICATION_ID = 1555;

    private PendingIntent studioAction(int action) {
        Intent intent = new Intent(this, SonoBusService.class);
        intent.setAction(STUDIO_ACTION);
        intent.putExtra("command", action);
        return PendingIntent.getService(this, action, intent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    public void updateStudioState(String group, int peers, boolean muted, boolean deafened, long elapsedMs) {
        boolean changed = !studioGroup.equals(group) || studioPeers != peers
                || studioMuted != muted || studioDeafened != deafened;
        if (!studioGroup.equals(group) || (studioSessionStart == 0 && !group.isEmpty())) {
            studioSessionStart = group.isEmpty() ? 0 : System.currentTimeMillis() - Math.max(0L, elapsedMs);
        }
        studioGroup = group;
        studioPeers = peers;
        studioMuted = muted;
        studioDeafened = deafened;
        if (changed && studioForeground)
            mNotificationManager.notify(STUDIO_NOTIFICATION_ID, buildStudioNotification());
    }
    
    public static final int NOTIFICATION_ID_FOREGROUND_SERVICE = 8468343;

    private IBinder mBinder = new MyBinder();
    
    @Nullable
    @Override
    public IBinder onBind(Intent intent) {
        return mBinder;
    }
    @Override
    public void onCreate() {
        super.onCreate();

        if (BuildConfig.DEBUG) Log.d(TAG, "SonoBus service created");            

        mNotificationManager = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        
        //doStartForeground();
    }
    
    public void makeForegroundActive(boolean flag) 
    {
        if (flag) {
            doStartForeground();
        }
        else {
            studioForeground = false;
            stopForeground(true);
        }
    }
    
    private Notification buildStudioNotification()
    {
        Bitmap icon = BitmapFactory.decodeResource(getResources(),
                                                   R.drawable.icon);
        
        //Toast.makeText(this,"Creating Notification",Toast.LENGTH_SHORT).show();
        
        // handle build version above android oreo
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.O &&
            mNotificationManager.getNotificationChannel(FOREGROUND_CHANNEL_ID) == null) {
            CharSequence name = "SonoBus Studio Audio"; //getString(R.string.text_name_notification);
            int importance = NotificationManager.IMPORTANCE_LOW;
            NotificationChannel channel = new NotificationChannel(FOREGROUND_CHANNEL_ID, name, importance);
            channel.enableVibration(false);
            mNotificationManager.createNotificationChannel(channel);
            //Log.d(TAG, "starting notification on O");            
        }
        
        Intent notificationIntent = new Intent(this, SonoBusActivity.class);
        notificationIntent.setAction(Intent.ACTION_MAIN);
        notificationIntent.addCategory(Intent.CATEGORY_LAUNCHER);
        notificationIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        
        // if min sdk goes below honeycomb
        /*if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.HONEYCOMB) {
         notificationIntent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
         } else {
         notificationIntent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
         }*/
		 
        int immutableflag = 0x04000000; // done to avoid version checking
        
		PendingIntent pendingIntent = PendingIntent.getActivity(this, 0, notificationIntent, PendingIntent.FLAG_UPDATE_CURRENT | immutableflag);
        
        
        NotificationCompat.Builder notificationBuilder;
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.O) {
            notificationBuilder = new NotificationCompat.Builder(this, FOREGROUND_CHANNEL_ID);
        } else {
            notificationBuilder = new NotificationCompat.Builder(this);
        }
        
        notificationBuilder.setContentTitle(studioGroup.isEmpty() ? "SonoBus Studio" : studioGroup)
        .setContentText(studioGroup.isEmpty() ? "Audio engine active" : (studioPeers + 1) + " participants" + (studioMuted ? " · Mic muted" : "") + (studioDeafened ? " · Others muted" : ""))
        .setOnlyAlertOnce(true)
        .setAutoCancel(false)
        .setCategory(NotificationCompat.CATEGORY_SERVICE)
        .setPriority(NotificationCompat.PRIORITY_LOW)
        .setContentIntent(pendingIntent)
        .setSmallIcon(R.drawable.ic_notify)
        //.setPriority(Notification.PRIORITY_MAX)
        .setLargeIcon(Bitmap.createScaledBitmap(icon, 128, 128, false))
        .setOngoing(true).build();
        
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.LOLLIPOP) {
            notificationBuilder.setVisibility(NotificationCompat.VISIBILITY_PRIVATE);
        }
        
        notificationBuilder.setShowWhen(!studioGroup.isEmpty());
        if (!studioGroup.isEmpty()) {
            notificationBuilder.setWhen(studioSessionStart).setUsesChronometer(true);
            notificationBuilder.addAction(android.R.drawable.ic_btn_speak_now,
                    studioMuted ? "Unmute" : "Mute", studioAction(1));
            notificationBuilder.addAction(android.R.drawable.ic_lock_silent_mode,
                    studioDeafened ? "Hear others" : "Deafen", studioAction(2));
            notificationBuilder.addAction(android.R.drawable.ic_menu_close_clear_cancel,
                    "Disconnect", studioAction(3));
        }
        return notificationBuilder.build();
    }

    public void doStartForeground() {
        Notification notification = buildStudioNotification();
        // Keep the existing lifecycle; request recording only after user permission.
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            int types = android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK;
            if (checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == android.content.pm.PackageManager.PERMISSION_GRANTED) {
                types |= android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE;
            }
            startForeground(STUDIO_NOTIFICATION_ID, notification, types);
        } else {
            startForeground(STUDIO_NOTIFICATION_ID, notification);
        }
        studioForeground = true;
        
    }
    
    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {

        if (intent != null && STUDIO_ACTION.equals(intent.getAction())) {
            if (studioForeground && !studioGroup.isEmpty())
                SonoBusActivity.dispatchStudioNotificationAction(intent.getIntExtra("command", 0));
        }
        return START_STICKY;
    }
    @Override
    public void onDestroy() {
       studioForeground = false;
       super.onDestroy();
       if (BuildConfig.DEBUG) Log.d(TAG, "SonoBus service stopped");            

    }
    
    public class MyBinder extends Binder {
        SonoBusService getService() {
            return SonoBusService.this;
        }
    }
    
}
