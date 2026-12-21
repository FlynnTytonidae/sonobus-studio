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
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.ColorDrawable;
import android.widget.*;
import android.content.res.ColorStateList;
import android.app.Dialog;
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
    StudioVideo video;
    public final void openStudioVideo(String css,String group) {
        runOnUiThread(() -> {
            if (video!=null || isFinishing() || isDestroyed()) return;
            try {
                video=new StudioVideo(this,css,group);
                video.show();
            } catch (RuntimeException e) {
                if(video!=null) video.close();
                Toast.makeText(this,"Studio Video needs a current Android System WebView.",Toast.LENGTH_LONG).show();
            }
        });
    }
    void videoSend(boolean enabled) {studioNotificationAction(92,enabled?1L:0L);}
    void videoPending(boolean pending) {studioNotificationAction(91,pending?1L:0L);}
 
    SonoBusService sbService = null;
    private static WeakReference<SonoBusActivity> studioActivity = new WeakReference<>(null);
    private native void studioNotificationAction(int action, long value);
    private final Handler studioPermissionHandler = new Handler(Looper.getMainLooper());
    private static final int STUDIO_PERMISSION_REQUEST = 4931;
    private static final String PERMISSION_PREFS = "studio_permissions_v13";
    private boolean studioPermissionsInFlight = false;
    private boolean studioResumed = false;
    private boolean studioManualPermission = false;
    private boolean studioCapturePrompt = false;
    private static final int PHONE_CAPTURE_REQUEST = 4932;
    private int phoneCaptureMode = 1;
    private int[] phoneCaptureUids = new int[0];
    private native void studioPhoneSamples(short[] samples, int count);
    private native void studioPhoneActive(boolean active);

    static void pushPhoneSamples(short[] samples, int count) {
        SonoBusActivity activity = studioActivity.get();
        if (activity != null) activity.studioPhoneSamples(samples, count);
    }
    static void setPhoneActive(boolean active) {
        SonoBusActivity activity = studioActivity.get();
        if (activity != null) activity.studioPhoneActive(active);
    }
    private int studioCancelledRequests = 0;
    private final Runnable studioPermissionPrompt = () -> requestStudioPermissions();

    private void scheduleStudioPermissions(long delay) {
        studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
        if (studioResumed && !studioPermissionsInFlight)
            studioPermissionHandler.postDelayed(studioPermissionPrompt, delay);
    }

    private void requestStudioPermissions() {
        if (isFinishing() || isDestroyed() || !studioResumed || studioPermissionsInFlight || video!=null) return;
        // JUCE requests microphone access separately. Wait for its permission
        // dialog (or any other system dialog) to return focus to this window.
        if (!studioManualPermission && !hasWindowFocus()) return;
        if (studioCapturePrompt || studioCancelledRequests >= 3) return;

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
        studioManualPermission = false;
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if(requestCode==StudioVideo.CAMERA_REQUEST){
            if(video!=null) video.cameraResult(results.length>0 && results[0]==PackageManager.PERMISSION_GRANTED);
            return;
        }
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
            boolean denied = false;
            for (int result : results) if (result != PackageManager.PERMISSION_GRANTED) denied = true;
            if (denied && studioManualPermission) {
                studioManualPermission = false;
                Toast.makeText(this, "Android did not grant the permission. Use App settings if no prompt appeared.", Toast.LENGTH_LONG).show();
            }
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
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Studio permissions")
                .setMessage("Microphone: " + (mic ? "Allowed" : "Not allowed")
                        + "\nNotifications: " + (notifications ? "Allowed" : "Not allowed")
                        + "\nMusic and audio: " + (audio ? "Allowed" : "Not allowed")
                        + "\n\nAndroid only shows permission dialogs for permissions that are not already granted. If a request is blocked by Android, use App settings.")
                .setPositiveButton("Request permissions", (dialog, which) -> {
                    studioCancelledRequests = 0;
                    // Allow a single fresh pass for each missing permission.
                    getSharedPreferences(PERMISSION_PREFS, MODE_PRIVATE).edit().clear().apply();
                    studioManualPermission = true;
                    studioPermissionsInFlight = false;
                    studioPermissionHandler.postDelayed(this::requestStudioPermissions, 350);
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

    private int studioDp(float n) {
        return Math.round(n * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable studioSurface(int fill, int border, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(studioDp(radius));
        if (border != 0) d.setStroke(studioDp(1), border);
        return d;
    }

    private TextView studioText(String text, float size, int color) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextSize(size);
        v.setTextColor(color);
        v.setIncludeFontPadding(false);
        return v;
    }

    private TextView studioSettingsButton(String title, Runnable action) {
        TextView button = studioText(title, 14, 0xffdddddd);
        button.setGravity(Gravity.CENTER);
        button.setPadding(studioDp(10), studioDp(10), studioDp(10), studioDp(10));
        button.setMinHeight(studioDp(44));
        button.setBackground(studioSurface(0xff252525, 0xff424242, 5));
        button.setClickable(true);
        button.setFocusable(true);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private void openStudioPromotionSettings() {
        try {
            Intent i = new Intent("android.settings.APP_NOTIFICATION_PROMOTION_SETTINGS");
            i.putExtra(android.provider.Settings.EXTRA_APP_PACKAGE, getPackageName());
            startActivity(i);
        } catch (Exception e) {
            Intent i = new Intent(android.provider.Settings.ACTION_APP_NOTIFICATION_SETTINGS);
            i.putExtra(android.provider.Settings.EXTRA_APP_PACKAGE, getPackageName());
            startActivity(i);
        }
    }

    public final void showStudioAndroidSettings() {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            Dialog dialog = new Dialog(this);
            dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
            LinearLayout panel = new LinearLayout(this);
            panel.setOrientation(LinearLayout.VERTICAL);
            panel.setPadding(studioDp(14), studioDp(14), studioDp(14), studioDp(14));
            panel.setBackground(studioSurface(0xff191919, 0xff414141, 8));
            TextView heading = studioText("Studio notifications", 19, 0xff4ca9e1);
            panel.addView(heading);
            TextView sub = studioText("Choose how ongoing voice sessions appear.", 13, 0xffaaaaaa);
            LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(-1, -2);
            sp.topMargin = studioDp(7); sp.bottomMargin = studioDp(12);
            panel.addView(sub, sp);

            String[] titles = {"Native call / Live Alerts", "Compact icon controls",
                    "Standard Live Alerts", "Standard notification"};
            String[] descriptions = {"System call capsule and call controls",
                    "Circular icon-only buttons; no Live Alerts",
                    "Standard layout with promotion request",
                    "Compatibility fallback"};
            int selected = SonoBusService.notificationMode(this);
            for (int index = 0; index < titles.length; index++) {
                final int mode = index;
                boolean active = selected == index;
                LinearLayout row = new LinearLayout(this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setOrientation(LinearLayout.HORIZONTAL);
                row.setPadding(studioDp(10), studioDp(10), studioDp(10), studioDp(10));
                row.setBackground(studioSurface(active ? 0xff233340 : 0xff222222,
                        active ? 0xff4ca9e1 : 0xff383838, 5));
                LinearLayout labels = new LinearLayout(this);
                labels.setOrientation(LinearLayout.VERTICAL);
                labels.addView(studioText(titles[index], 15, 0xffe1e1e1));
                TextView description = studioText(descriptions[index], 12, 0xffb0b0b0);
                LinearLayout.LayoutParams dp = new LinearLayout.LayoutParams(-1, -2);
                dp.topMargin = studioDp(4);
                labels.addView(description, dp);
                row.addView(labels, new LinearLayout.LayoutParams(0, -2, 1));
                RadioButton indicator = new RadioButton(this);
                indicator.setButtonTintList(ColorStateList.valueOf(active ? 0xff4ca9e1 : 0xff8b8b8b));
                indicator.setChecked(active);
                indicator.setClickable(false);
                indicator.setFocusable(false);
                indicator.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
                row.addView(indicator, new LinearLayout.LayoutParams(-2, -2));
                row.setContentDescription(titles[index] + (active ? ", selected" : ""));
                row.setFocusable(true);
                row.setOnClickListener(v -> {
                    getSharedPreferences(SonoBusService.PREFS, MODE_PRIVATE).edit()
                            .putInt(SonoBusService.NOTIFICATION_MODE, mode).apply();
                    if (sbService != null) sbService.refreshStudioNotification();
                    dialog.dismiss();
                });
                LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(-1, -2);
                rp.bottomMargin = studioDp(6);
                panel.addView(row, rp);
            }

            LinearLayout tools = new LinearLayout(this);
            tools.setOrientation(LinearLayout.HORIZONTAL);
            TextView status = studioSettingsButton("Status", () -> {
                dialog.dismiss();
                String permission = SonoBusService.promotionPermission(this);
                String posted = sbService == null ? "No active service" : sbService.promotionStatus();
                new android.app.AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                        .setTitle("Live Alerts status")
                        .setMessage("Permission: " + permission + "\nNotification: " + posted
                                + "\n\nCompact icon controls cannot be promoted.")
                        .setPositiveButton("OK", null).show();
            });
            TextView permissions = studioSettingsButton("Permissions", () -> {
                dialog.dismiss();
                studioPermissionHandler.postDelayed(this::showStudioPermissionStatus, 250);
            });
            LinearLayout.LayoutParams left = new LinearLayout.LayoutParams(0, -2, 1);
            left.rightMargin = studioDp(6);
            tools.addView(status, left);
            tools.addView(permissions, new LinearLayout.LayoutParams(0, -2, 1));
            panel.addView(tools);
            TextView liveSettings = studioSettingsButton("System Live Alerts settings", () -> {
                dialog.dismiss(); openStudioPromotionSettings();
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
            lp.topMargin = studioDp(6);
            panel.addView(liveSettings, lp);
            TextView close = studioSettingsButton("Close", dialog::dismiss);
            LinearLayout.LayoutParams cp = new LinearLayout.LayoutParams(-1, -2);
            cp.topMargin = studioDp(6);
            panel.addView(close, cp);
            ScrollView scroll = new ScrollView(this);
            scroll.setFillViewport(false);
            scroll.addView(panel);
            dialog.setContentView(scroll);
            dialog.show();
            if (dialog.getWindow() != null) {
                Window window = dialog.getWindow();
                window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
                window.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
                window.setDimAmount(0.55f);
                int width = Math.min(getResources().getDisplayMetrics().widthPixels - studioDp(24), studioDp(440));
                int height = Math.min(studioDp(530), getResources().getDisplayMetrics().heightPixels - studioDp(80));
                panel.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                              View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
                window.setLayout(width, Math.min(height, panel.getMeasuredHeight()));
            }
        });
    }

    public final void studioPhoneSetEffects(int flags) {
        StudioPhoneCapture.mono = (flags & 1) != 0;
        StudioPhoneCapture.highpass = (flags & 2) != 0;
        StudioPhoneCapture.lowpass = (flags & 4) != 0;
        StudioPhoneCapture.compressor = (flags & 8) != 0;
    }

    private android.window.OnBackInvokedCallback studioBackCallback;
    private long lastStudioBack;
    private void studioBack(){
        long now=android.os.SystemClock.uptimeMillis();
        if(now-lastStudioBack<160)return;
        lastStudioBack=now;
        Log.i(TAG,"Studio back gesture intercepted");
        try { studioNotificationAction(90,0L); }
        catch(LinkageError e){ Log.e(TAG,"Studio back bridge unavailable",e);moveTaskToBack(true); }
    }
    @Override public void onBackPressed(){studioBack();}
    @Override public boolean dispatchKeyEvent(KeyEvent event){
        if(event.getKeyCode()==KeyEvent.KEYCODE_BACK){
            if(event.getAction()==KeyEvent.ACTION_UP&&!event.isCanceled())studioBack();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }
    public final void studioBackToHome(){runOnUiThread(()->moveTaskToBack(true));}
    public final int studioAnalysisInset(int edge){
        android.view.View decor=getWindow().getDecorView();
        if(Build.VERSION.SDK_INT<28)return 0;
        android.view.WindowInsets insets=decor.getRootWindowInsets();
        if(insets==null)return 0;
        android.view.DisplayCutout cut=insets.getDisplayCutout();
        int px=0;
        if(cut!=null){switch(edge){case 0:px=cut.getSafeInsetTop();break;case 1:px=cut.getSafeInsetLeft();break;case 2:px=cut.getSafeInsetRight();break;case 3:px=cut.getSafeInsetBottom();break;}}
        if(Build.VERSION.SDK_INT>=30 && edge==0)px=Math.max(px,insets.getInsetsIgnoringVisibility(android.view.WindowInsets.Type.statusBars()).top);
        return (int)Math.ceil(px/getResources().getDisplayMetrics().density);
    }
    private boolean studioAnalysisFull=false;
    public final void studioAnalysisImmersive(int value) {
        runOnUiThread(() -> {
            studioAnalysisFull=value!=0;
            android.view.View decor=getWindow().getDecorView();
            if(android.os.Build.VERSION.SDK_INT>=30){
                android.view.WindowInsetsController ctl=getWindow().getInsetsController();
                if(ctl!=null){
                    if(studioAnalysisFull){ctl.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);ctl.hide(android.view.WindowInsets.Type.systemBars());}
                    else ctl.show(android.view.WindowInsets.Type.systemBars());
                }
            }else decor.setSystemUiVisibility(studioAnalysisFull?5894:0);
        });
    }
    public final void studioPhoneCommand(int command) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            if (command == 4) { if(StudioPhoneCapture.stopMixerAudio())return; stopService(new Intent(this, StudioPhoneCapture.class)); studioNotificationAction(91,0L); return; }
            if (StudioPhoneCapture.running || studioCapturePrompt) return;
            if (command == 2) { selectPhoneApps(); return; }
            if (command == 0 || command == 1) { phoneCaptureMode = command; requestPhoneCapture(); }
        });
    }

    private void requestPhoneCapture() {
        if (Build.VERSION.SDK_INT < 29) {
            Toast.makeText(this, "Phone audio sharing requires Android 10 or later.", Toast.LENGTH_LONG).show();
            return;
        }
        if (phoneCaptureMode == 2 && phoneCaptureUids.length == 0) {
            Toast.makeText(this, "Select at least one app first.", Toast.LENGTH_LONG).show();
            return;
        }
        if (checkSelfPermission(android.Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            Toast.makeText(this, "Microphone permission is required by Android for playback capture.", Toast.LENGTH_LONG).show();
            return;
        }
        studioCapturePrompt = true;
        // Keep the native audio engine alive during Android's consent activity,
        // even before any network connection or peer exists.
        studioNotificationAction(91,1L);
        try {
            android.media.projection.MediaProjectionManager mgr =
                    (android.media.projection.MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);
            startActivityForResult(mgr.createScreenCaptureIntent(), PHONE_CAPTURE_REQUEST);
        } catch (RuntimeException e) {
            studioCapturePrompt = false;
            studioNotificationAction(91,0L);
            Toast.makeText(this, "Unable to open Android audio sharing permission.", Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if(requestCode==StudioVideo.SCREEN_REQUEST){
            if(video!=null) video.captureResult(resultCode,data);
            return;
        }
        if (requestCode != PHONE_CAPTURE_REQUEST) return;
        studioCapturePrompt = false;
        if (resultCode != RESULT_OK || data == null) { studioNotificationAction(91,0L); return; }
        Intent service = new Intent(this, StudioPhoneCapture.class);
        service.putExtra("result", resultCode);
        service.putExtra("projection", data);
        service.putExtra("mode", phoneCaptureMode);
        service.putExtra("uids", phoneCaptureUids);
        StudioPhoneCapture.gain = 1f;
        StudioPhoneCapture.muted = false;
        try { startForegroundService(service); }
        catch (RuntimeException e) { studioNotificationAction(91,0L); Toast.makeText(this, "Audio sharing could not start.", Toast.LENGTH_LONG).show(); }
    }

    private void selectPhoneApps() {
        Intent launcher = new Intent(Intent.ACTION_MAIN);
        launcher.addCategory(Intent.CATEGORY_LAUNCHER);
        List<android.content.pm.ResolveInfo> apps = getPackageManager().queryIntentActivities(launcher, 0);
        TreeMap<String,Integer> choices = new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
        for (android.content.pm.ResolveInfo app : apps) {
            if (app.activityInfo == null || app.activityInfo.applicationInfo == null) continue;
            int uid = app.activityInfo.applicationInfo.uid;
            if (uid == android.os.Process.myUid() || app.activityInfo.packageName.startsWith("com.sonosaurus.sonobus")) continue;
            choices.put(app.loadLabel(getPackageManager()).toString() + "  (" + app.activityInfo.packageName + ")", uid);
        }
        String[] names = choices.keySet().toArray(new String[0]);
        Integer[] uids = choices.values().toArray(new Integer[0]);
        boolean[] checked = new boolean[uids.length];
        for (int i=0;i<uids.length;i++) for (int selected : phoneCaptureUids) if (uids[i] == selected) checked[i] = true;
        Dialog dialog = new Dialog(this);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(studioDp(12),studioDp(12),studioDp(12),studioDp(12));
        panel.setBackground(studioSurface(0xff191919,0xff414141,8));
        panel.addView(studioText("Select phone audio sources",17,0xff4ca9e1));
        panel.addView(studioText("Only apps that allow Android playback capture can be heard.",12,0xffaaaaaa));
        ScrollView scroll = new ScrollView(this);
        LinearLayout list = new LinearLayout(this); list.setOrientation(LinearLayout.VERTICAL);
        for (int i=0;i<names.length;i++) {
            final int index=i;
            CheckBox check=new CheckBox(new android.view.ContextThemeWrapper(this,android.R.style.Theme_Material));
            check.setText(names[i]);check.setTextSize(14);check.setTextColor(0xffdddddd);
            check.setButtonTintList(ColorStateList.valueOf(0xff4ca9e1));check.setChecked(checked[i]);
            check.setOnCheckedChangeListener((button,on)->checked[index]=on);
            list.addView(check);
        }
        scroll.addView(list);
        panel.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        panel.addView(studioSettingsButton("Share selected apps", () -> {
            ArrayList<Integer> selected=new ArrayList<>();
            for(int i=0;i<uids.length;i++)if(checked[i]&&!selected.contains(uids[i]))selected.add(uids[i]);
            if(selected.isEmpty()){Toast.makeText(this,"Select at least one app.",Toast.LENGTH_SHORT).show();return;}
            phoneCaptureUids=new int[selected.size()];
            for(int i=0;i<selected.size();i++)phoneCaptureUids[i]=selected.get(i);
            phoneCaptureMode=2;dialog.dismiss();requestPhoneCapture();
        }));
        panel.addView(studioSettingsButton("Cancel",dialog::dismiss));
        dialog.setContentView(panel);dialog.show();
        Window w=dialog.getWindow();
        if(w!=null){
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            w.setLayout(Math.min(getResources().getDisplayMetrics().widthPixels-studioDp(24),studioDp(440)),
                        Math.min(getResources().getDisplayMetrics().heightPixels-studioDp(80),studioDp(520)));
        }
    }

    public final void updateStudioMedia(String name, boolean playing, long positionMs, long durationMs) {
        if (sbService != null) {
            try { sbService.updateStudioMedia(name, playing, positionMs, durationMs); }
            catch (RuntimeException e) { Log.w(TAG, "Media update failed", e); }
        }
    }

    public final void updateStudioNotification(String group, int peers, boolean muted, boolean deafened, long elapsedMs, boolean sending, boolean sourceMuted) {
        runOnUiThread(() -> {if(video!=null) video.state(group,muted || sourceMuted,sending);});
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
        if(hasFocus && studioAnalysisFull)studioAnalysisImmersive(1);
        if (hasFocus) scheduleStudioPermissions(900);
        else if (!studioManualPermission) studioPermissionHandler.removeCallbacks(studioPermissionPrompt);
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
        if(Build.VERSION.SDK_INT>=33){
            studioBackCallback=()->studioBack();
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,studioBackCallback);
        }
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
        if(video!=null) video.close();
        // A destroyed activity has no native mixer to receive captured samples.
        stopService(new Intent(this, StudioPhoneCapture.class));
        studioNotificationAction(91,0L);
        if (studioActivity.get() == this) studioActivity.clear();
        if(Build.VERSION.SDK_INT>=33 && studioBackCallback!=null){getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(studioBackCallback);studioBackCallback=null;}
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
