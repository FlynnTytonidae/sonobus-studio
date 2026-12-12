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
import android.app.Person;
import android.graphics.drawable.Icon;
import android.widget.RemoteViews;
import android.content.ComponentName;
import android.service.quicksettings.TileService;
import java.lang.ref.WeakReference;
import android.os.Bundle;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.media.MediaMetadata;
import androidx.annotation.Nullable;
import androidx.core.app.NotificationCompat;

import android.util.Log;

public class SonoBusService extends Service {

     private final static String TAG = "SonoBus";
    private final static String FOREGROUND_CHANNEL_ID = "foreground_audio_sonobus";
    private NotificationManager mNotificationManager;
    private boolean studioForeground = false;
    private int studioForegroundTypes = 0;
    private String studioGroup = "";
    private int studioPeers = 0;
    private boolean studioMuted = false, studioDeafened = false;
    private long studioSessionStart = 0;
    private static final String STUDIO_ACTION = "com.sonosaurus.sonobus.studio.NOTIFICATION_ACTION";
    private static final int STUDIO_NOTIFICATION_ID = 1555;
    private static final int MEDIA_NOTIFICATION_ID = 1556;
    private static final String MEDIA_CHANNEL = "studio_file_playback";
    private MediaSession studioMediaSession;
    private String mediaName = "";
    private boolean mediaPlaying = false;
    private long mediaPosition, mediaDuration;
    private boolean mediaPublished = false;
    private static final String CALL_CHANNEL = "studio_voice_session";
    static final String PREFS = "studio_android";
    static final String NOTIFICATION_MODE = "notification_mode";
    private static WeakReference<SonoBusService> running = new WeakReference<>(null);

    static SonoBusService current() { return running.get(); }
    boolean hasActiveGroup() { return studioForeground && !studioGroup.isEmpty(); }
    boolean isMuted() { return studioMuted; }
    boolean isDeafened() { return studioDeafened; }
    void tileAction(int command) {
        if (hasActiveGroup()) SonoBusActivity.dispatchStudioNotificationAction(command);
    }

    private void refreshTiles() {
        try {
            TileService.requestListeningState(this, new ComponentName(this, StudioMuteTile.class));
            TileService.requestListeningState(this, new ComponentName(this, StudioDeafenTile.class));
        } catch (RuntimeException e) {
            Log.w(TAG, "Quick Settings refresh failed; continuing audio session", e);
        }
    }

    static int notificationMode(android.content.Context context) {
        // A firmware-specific notification must never be the default on a fresh install.
        return context.getSharedPreferences(PREFS, MODE_PRIVATE).getInt(NOTIFICATION_MODE, 3);
    }

    void refreshStudioNotification() {
        if (!studioForeground) return;
        try {
            mNotificationManager.notify(STUDIO_NOTIFICATION_ID, buildStudioNotification());
        } catch (RuntimeException e) {
            Log.w(TAG, "Experimental notification rejected; using standard service notification", e);
            try {
                mNotificationManager.notify(STUDIO_NOTIFICATION_ID, buildStandardNotification());
            } catch (RuntimeException fallbackError) {
                Log.w(TAG, "Standard notification refresh failed", fallbackError);
            }
        }
    }

    static String promotionPermission(android.content.Context context) {
        if (Build.VERSION.SDK_INT < 36) return "Unavailable on this Android version";
        try {
            NotificationManager manager = context.getSystemService(NotificationManager.class);
            boolean allowed = (Boolean) NotificationManager.class
                    .getMethod("canPostPromotedNotifications").invoke(manager);
            return allowed ? "Allowed by Android" : "Disabled in system settings";
        } catch (Exception e) {
            return "Not exposed by this firmware";
        }
    }

    String promotionStatus() {
        if (!hasActiveGroup()) return "Connect to a group to check";
        if (notificationMode(this) == 1) return "Custom icon mode is not eligible";
        if (notificationMode(this) == 3) return "Standard compatibility mode";
        if (Build.VERSION.SDK_INT < 36) return "Unavailable";
        try {
            Notification n = buildStudioNotification();
            boolean eligible = (Boolean) Notification.class.getMethod("hasPromotableCharacteristics").invoke(n);
            int flag = Notification.class.getField("FLAG_PROMOTED_ONGOING").getInt(null);
            for (android.service.notification.StatusBarNotification posted : mNotificationManager.getActiveNotifications()) {
                if (posted.getId() == STUDIO_NOTIFICATION_ID)
                    return ((posted.getNotification().flags & flag) != 0 ? "Promoted by Android" :
                            eligible ? "Eligible, not promoted" : "Not eligible");
            }
            return eligible ? "Eligible; not posted" : "Not eligible";
        } catch (Exception e) {
            return "Status unavailable on this firmware";
        }
    }

    private String groupSummary() {
        return (studioPeers + 1) + " participants" + (studioMuted ? " · Mic muted" : "")
                + (studioDeafened ? " · Others muted" : "");
    }

    private RemoteViews makeCallControls(int layout) {
        RemoteViews controls = new RemoteViews(getPackageName(), layout);
        controls.setTextViewText(R.id.studio_call_title, studioGroup);
        controls.setTextViewText(R.id.studio_call_status, groupSummary());
        controls.setImageViewResource(R.id.studio_call_mic, micIcon());
        controls.setImageViewResource(R.id.studio_call_hear, hearIcon());
        controls.setContentDescription(R.id.studio_call_mic, studioMuted ? "Unmute" : "Mute");
        controls.setContentDescription(R.id.studio_call_hear, studioDeafened ? "Hear others" : "Deafen");
        controls.setOnClickPendingIntent(R.id.studio_call_mic, studioAction(1));
        controls.setOnClickPendingIntent(R.id.studio_call_hear, studioAction(2));
        controls.setOnClickPendingIntent(R.id.studio_call_end, studioAction(3));
        return controls;
    }

    private Notification buildCallNotification(int mode) {
        if (Build.VERSION.SDK_INT >= 26 && mNotificationManager.getNotificationChannel(CALL_CHANNEL) == null) {
            NotificationChannel channel = new NotificationChannel(CALL_CHANNEL,
                    "SonoBus voice sessions", NotificationManager.IMPORTANCE_DEFAULT);
            channel.setSound(null, null);
            channel.enableVibration(false);
            mNotificationManager.createNotificationChannel(channel);
        }
        // Custom RemoteViews are not a native call template. Keep them in the
        // foreground service's existing channel and avoid OEM call rewriting.
        String channelId = mode == 1 ? FOREGROUND_CHANNEL_ID : CALL_CHANNEL;
        Notification.Builder b = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, channelId) : new Notification.Builder(this);
        b.setContentTitle(studioGroup)
                .setContentText(groupSummary())
                .setContentIntent(studioOpenApp())
                .setSmallIcon(R.drawable.ic_notify)
                .setOngoing(true).setOnlyAlertOnce(true).setAutoCancel(false)
                .setVisibility(Notification.VISIBILITY_PRIVATE)
                .setWhen(studioSessionStart).setShowWhen(true).setUsesChronometer(true)
                .setCategory(mode == 1 ? Notification.CATEGORY_SERVICE : Notification.CATEGORY_CALL);
        if (Build.VERSION.SDK_INT >= 26) b.setColorized(false);
        if (mode == 1) {
            RemoteViews expanded = makeCallControls(R.layout.studio_call_controls);
            RemoteViews compact = makeCallControls(R.layout.studio_call_compact);
            b.setStyle(new Notification.DecoratedCustomViewStyle());
            b.setCustomContentView(compact);
            b.setCustomBigContentView(expanded);
            b.setCustomHeadsUpContentView(expanded);

        } else {
            b.addAction(new Notification.Action.Builder(micIcon(), studioMuted ? "Unmute" : "Mute", studioAction(1)).build());
            b.addAction(new Notification.Action.Builder(hearIcon(), studioDeafened ? "Hear" : "Deafen", studioAction(2)).build());
            if (Build.VERSION.SDK_INT >= 31 && mode == 0) {
                Person person = new Person.Builder().setName(studioGroup)
                        .setIcon(Icon.createWithResource(this, R.drawable.icon)).build();
                b.setStyle(Notification.CallStyle.forOngoingCall(person, studioAction(3)));
            } else {
                b.addAction(new Notification.Action.Builder(R.drawable.studio_hangup, "Disconnect", studioAction(3)).build());
            }
            if (Build.VERSION.SDK_INT >= 36) {
                Bundle extras = new Bundle();
                extras.putBoolean("android.requestPromotedOngoing", true);
                b.addExtras(extras);
                // Use only public SDK methods; reflection lets the current SDK 33
                // compilation remain compatible with Android 16/17 devices.
                try {
                    Notification.Builder.class.getMethod("setRequestPromotedOngoing", boolean.class).invoke(b, true);
                } catch (Exception ignored) {}
            }
        }
        return b.build();
    }

    private PendingIntent studioOpenApp() {
        Intent intent = new Intent(this, SonoBusActivity.class);
        intent.setAction(Intent.ACTION_MAIN);
        intent.addCategory(Intent.CATEGORY_LAUNCHER);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        return PendingIntent.getActivity(this, 0, intent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    private int micIcon() { return studioMuted ? R.drawable.studio_mic_off : R.drawable.studio_mic; }
    private int hearIcon() { return studioDeafened ? R.drawable.studio_hear_off : R.drawable.studio_hear; }

    private void ensureMediaSession() {
        if (studioMediaSession != null) return;
        studioMediaSession = new MediaSession(this, "SonoBus Studio file player");
        studioMediaSession.setSessionActivity(studioOpenApp());
        studioMediaSession.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { dispatchMedia(4, 0); }
            @Override public void onPause() { dispatchMedia(5, 0); }
            @Override public void onStop() { dispatchMedia(5, 0); }
            @Override public void onSkipToPrevious() { dispatchMedia(6, 0); }
            @Override public void onSeekTo(long pos) { dispatchMedia(7, pos); }
            @Override public void onCustomAction(String action, Bundle extras) {
                if ("studio_mute".equals(action)) dispatchMedia(1, 0);
                if ("studio_deafen".equals(action)) dispatchMedia(2, 0);
                if ("studio_disconnect".equals(action)) dispatchMedia(3, 0);
            }
        }, new Handler(Looper.getMainLooper()));
    }

    private void dispatchMedia(int command, long value) {
        if (studioForeground && mediaPublished && !mediaName.isEmpty())
            SonoBusActivity.dispatchStudioNotificationAction(command, value);
    }

    private void releaseMediaSession() {
        if (studioMediaSession != null) {
            studioMediaSession.setActive(false);
            studioMediaSession.release();
            studioMediaSession = null;
        }
        mediaPublished = false;
        if (mNotificationManager != null) mNotificationManager.cancel(MEDIA_NOTIFICATION_ID);
    }

    public void updateStudioMedia(String name, boolean playing, long positionMs, long durationMs) {
        boolean changed = !mediaName.equals(name) || mediaPlaying != playing || mediaDuration != durationMs;
        mediaName = name;
        mediaPlaying = playing;
        mediaPosition = Math.max(0, positionMs);
        mediaDuration = Math.max(0, durationMs);
        // Don't claim a media session for a call or an unopened/never-played clip.
        if (!studioForeground || name.isEmpty() || durationMs <= 0) {
            releaseMediaSession();
            return;
        }
        if (!playing && !mediaPublished) return;
        publishMedia(changed || !mediaPublished);
    }

    private void publishMedia(boolean refreshNotification) {
        if (!studioForeground || mediaName.isEmpty()) return;
        ensureMediaSession();
        if (refreshNotification) {
            studioMediaSession.setMetadata(new MediaMetadata.Builder()
                    .putString(MediaMetadata.METADATA_KEY_TITLE, mediaName)
                    .putString(MediaMetadata.METADATA_KEY_ARTIST, "SonoBus Studio")
                    .putLong(MediaMetadata.METADATA_KEY_DURATION, mediaDuration)
                    .build());
        }
        PlaybackState.Builder state = new PlaybackState.Builder()
                .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE
                        | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_SEEK_TO
                        | PlaybackState.ACTION_SKIP_TO_PREVIOUS | PlaybackState.ACTION_STOP)
                .setState(mediaPlaying ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED,
                        mediaPosition, mediaPlaying ? 1.0f : 0.0f, SystemClock.elapsedRealtime());
        if (!studioGroup.isEmpty()) {
            state.addCustomAction("studio_mute", studioMuted ? "Unmute" : "Mute", micIcon());
            state.addCustomAction("studio_deafen", studioDeafened ? "Hear others" : "Deafen", hearIcon());
            state.addCustomAction("studio_disconnect", "Disconnect", R.drawable.studio_hangup);
        }
        studioMediaSession.setPlaybackState(state.build());
        if (!mediaPublished) studioMediaSession.setActive(true);
        mediaPublished = true;
        if (!refreshNotification) return;

        if (Build.VERSION.SDK_INT >= 26 && mNotificationManager.getNotificationChannel(MEDIA_CHANNEL) == null) {
            NotificationChannel channel = new NotificationChannel(MEDIA_CHANNEL,
                    "SonoBus file playback", NotificationManager.IMPORTANCE_LOW);
            channel.setSound(null, null);
            channel.enableVibration(false);
            mNotificationManager.createNotificationChannel(channel);
        }
        Notification.Builder builder = Build.VERSION.SDK_INT >= 26
                ? new Notification.Builder(this, MEDIA_CHANNEL) : new Notification.Builder(this);
        builder.setSmallIcon(R.drawable.ic_notify)
                .setContentTitle(mediaName)
                .setContentText("SonoBus Studio")
                .setContentIntent(studioOpenApp())
                .setOnlyAlertOnce(true)
                .setShowWhen(false)
                .setOngoing(mediaPlaying)
                .setVisibility(Notification.VISIBILITY_PRIVATE)
                .setCategory(Notification.CATEGORY_TRANSPORT);
        builder.addAction(new Notification.Action.Builder(
                mediaPlaying ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play,
                mediaPlaying ? "Pause" : "Play", studioAction(mediaPlaying ? 5 : 4)).build());
        builder.addAction(new Notification.Action.Builder(android.R.drawable.ic_media_previous,
                "Restart", studioAction(6)).build());
        if (!studioGroup.isEmpty()) {
            builder.addAction(new Notification.Action.Builder(micIcon(),
                    studioMuted ? "Unmute" : "Mute", studioAction(1)).build());
            builder.addAction(new Notification.Action.Builder(hearIcon(),
                    studioDeafened ? "Hear others" : "Deafen", studioAction(2)).build());
            builder.addAction(new Notification.Action.Builder(R.drawable.studio_hangup,
                    "Disconnect", studioAction(3)).build());
        }
        Notification.MediaStyle style = new Notification.MediaStyle()
                .setMediaSession(studioMediaSession.getSessionToken());
        if (studioGroup.isEmpty()) style.setShowActionsInCompactView(0, 1);
        else style.setShowActionsInCompactView(0, 2, 3);
        builder.setStyle(style);
        mNotificationManager.notify(MEDIA_NOTIFICATION_ID, builder.build());
    }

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
        // Capture is user-controlled, not a property of a call/group.
        // Joining, leaving and reconnecting must retain the same projection.
        studioGroup = group;
        studioPeers = peers;
        studioMuted = muted;
        studioDeafened = deafened;
        if (changed) refreshTiles();
        if (changed && studioForeground) {
            refreshStudioNotification();
            if (mediaPublished) {
                try { publishMedia(true); }
                catch (RuntimeException e) { Log.w(TAG, "Media refresh failed", e); }
            }
        }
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
        running = new WeakReference<>(this);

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
            // The projection service owns its own foreground notification and lifetime.
            studioForeground = false;
            studioForegroundTypes = 0;
            refreshTiles();
            releaseMediaSession();
            stopForeground(true);
        }
    }
    
    private Notification buildStudioNotification()
    {
        int mode = notificationMode(this);
        if (!studioGroup.isEmpty() && mode >= 0 && mode <= 2) {
            try { return buildCallNotification(mode); }
            catch (RuntimeException e) { Log.w(TAG, "Call notification build failed; using standard", e); }
        }
        return buildStandardNotification();
    }

    private Notification buildStandardNotification()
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
            notificationBuilder.addAction(micIcon(),
                    studioMuted ? "Unmute" : "Mute", studioAction(1));
            notificationBuilder.addAction(hearIcon(),
                    studioDeafened ? "Hear others" : "Deafen", studioAction(2));
            notificationBuilder.addAction(R.drawable.studio_hangup,
                    "Disconnect", studioAction(3));
        }
        Notification result = notificationBuilder.build();
        if (Build.VERSION.SDK_INT >= 36 && !studioGroup.isEmpty()) {
            // Stable public API extras key (Android 16 QPR / 17). Using the
            // documented key keeps the existing compileSdk 33 build intact.
            // Compatibility mode must not request promotion, otherwise some
            // firmwares can retain a stale promoted card after switching modes.
            if (notificationMode(this) != 3 && notificationMode(this) != 1)
                result.extras.putBoolean("android.requestPromotedOngoing", true);
        }
        return result;
    }

    public void doStartForeground() {
        int types = android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK;
        if (Build.VERSION.SDK_INT >= 30 &&
                checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) == android.content.pm.PackageManager.PERMISSION_GRANTED)
            types |= android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE;

        // Resumes and repeated activation requests must not briefly overwrite
        // the chosen style with the compatibility notification.
        if (studioForeground && studioForegroundTypes == types) {
            refreshStudioNotification();
            return;
        }
        Notification notification = buildStandardNotification();
        if (Build.VERSION.SDK_INT >= 30)
            startForeground(STUDIO_NOTIFICATION_ID, notification, types);
        else
            startForeground(STUDIO_NOTIFICATION_ID, notification);
        studioForeground = true;
        studioForegroundTypes = types;
        refreshTiles();
        if (!studioGroup.isEmpty()) refreshStudioNotification();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {

        if (intent != null && STUDIO_ACTION.equals(intent.getAction())) {
            int command = intent.getIntExtra("command", 0);
            if (studioForeground && command >= 1 && command <= 3 && !studioGroup.isEmpty())
                SonoBusActivity.dispatchStudioNotificationAction(command);
            else if (command >= 4 && command <= 6)
                dispatchMedia(command, 0);
        }
        return START_STICKY;
    }
    @Override
    public void onDestroy() {
       stopService(new Intent(this, StudioPhoneCapture.class));
       studioForeground = false;
       if (running.get() == this) running.clear();
       refreshTiles();
       releaseMediaSession();
       super.onDestroy();
       if (BuildConfig.DEBUG) Log.d(TAG, "SonoBus service stopped");            

    }
    
    public class MyBinder extends Binder {
        SonoBusService getService() {
            return SonoBusService.this;
        }
    }
    
}
