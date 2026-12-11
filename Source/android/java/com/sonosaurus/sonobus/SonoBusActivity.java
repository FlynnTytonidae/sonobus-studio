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
        if (isFinishing() || isDestroyed() || !studioResumed || studioPermissionsInFlight) return;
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

    private int phoneGainDb = 0;
    private boolean phoneMono = false, phoneMute = false, phoneHighpass = false, phoneLowpass = false, phoneCompressor = false;
    private void applyPhoneMix() {
        StudioPhoneCapture.gain = (float)Math.pow(10, phoneGainDb / 20.0);
        StudioPhoneCapture.mono = phoneMono;
        StudioPhoneCapture.muted = phoneMute;
        StudioPhoneCapture.highpass = phoneHighpass;
        StudioPhoneCapture.lowpass = phoneLowpass;
        StudioPhoneCapture.compressor = phoneCompressor;
    }
    private void requestPhoneCapture() {
        if (Build.VERSION.SDK_INT < 29 || sbService == null || !sbService.hasActiveGroup()) {
            Toast.makeText(this, "Join a group first (Android 10+).", Toast.LENGTH_LONG).show();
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
        try {
            android.media.projection.MediaProjectionManager mgr =
                    (android.media.projection.MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);
            startActivityForResult(mgr.createScreenCaptureIntent(), PHONE_CAPTURE_REQUEST);
        } catch (RuntimeException e) {
            studioCapturePrompt = false;
            Toast.makeText(this, "Unable to open Android audio sharing permission.", Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PHONE_CAPTURE_REQUEST) return;
        studioCapturePrompt = false;
        if (resultCode != RESULT_OK || data == null || sbService == null || !sbService.hasActiveGroup()) return;
        Intent service = new Intent(this, StudioPhoneCapture.class);
        service.putExtra("result", resultCode);
        service.putExtra("projection", data);
        service.putExtra("mode", phoneCaptureMode);
        service.putExtra("uids", phoneCaptureUids);
        applyPhoneMix();
        try { startForegroundService(service); }
        catch (RuntimeException e) { Toast.makeText(this, "Audio sharing could not start.", Toast.LENGTH_LONG).show(); }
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
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_Material_Dialog_Alert)
                .setTitle("Select audio sources")
                .setMultiChoiceItems(names, checked, (d, which, value) -> checked[which] = value)
                .setPositiveButton("Apply", (d, w) -> {
                    ArrayList<Integer> selected = new ArrayList<>();
                    for (int i=0;i<uids.length;i++) if (checked[i] && !selected.contains(uids[i])) selected.add(uids[i]);
                    phoneCaptureUids = new int[selected.size()];
                    for (int i=0;i<selected.size();i++) phoneCaptureUids[i] = selected.get(i);
                    phoneCaptureMode = 2;
                    showStudioPhoneAudio();
                }).setNegativeButton("Cancel", (d,w) -> showStudioPhoneAudio()).show();
    }

    public final void showStudioPhoneAudio() {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            if (Build.VERSION.SDK_INT < 29) {
                Toast.makeText(this, "Phone audio requires Android 10 or newer.", Toast.LENGTH_LONG).show(); return;
            }
            Dialog dialog = new Dialog(this);
            dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
            LinearLayout panel = new LinearLayout(this);
            panel.setOrientation(LinearLayout.VERTICAL);
            panel.setPadding(studioDp(14),studioDp(14),studioDp(14),studioDp(14));
            panel.setBackground(studioSurface(0xff191919,0xff414141,8));
            panel.addView(studioText("Phone audio  /  Send mixer",19,0xff4ca9e1));
            TextView state = studioText(StudioPhoneCapture.status,13,0xffbcbcbc);
            state.setPadding(0,studioDp(8),0,studioDp(8)); panel.addView(state);
            ProgressBar level = new ProgressBar(this,null,android.R.attr.progressBarStyleHorizontal);
            level.setMax(60); level.setProgressTintList(ColorStateList.valueOf(0xff4ca9e1));
            panel.addView(level,new LinearLayout.LayoutParams(-1,studioDp(8)));
            final Handler meterHandler = new Handler(Looper.getMainLooper());
            Runnable meter = new Runnable(){public void run(){
                if (!dialog.isShowing()) return;
                float peak = StudioPhoneCapture.peak;
                double db = 20*Math.log10(Math.max(0.001,peak));
                level.setProgress((int)Math.max(0,Math.min(60,60+db)));
                state.setText(StudioPhoneCapture.status + (StudioPhoneCapture.running ? String.format(Locale.US,"  ·  %.1f dBFS",db) : ""));
                meterHandler.postDelayed(this,150);
            }};
            RadioGroup sources = new RadioGroup(this);
            String[] names = {"All capturable audio (no SonoBus)", "Media and games only", "Selected apps ("+phoneCaptureUids.length+")"};
            for(int i=0;i<names.length;i++){
                RadioButton b = new RadioButton(this); b.setId(6000+i); b.setText(names[i]); b.setTextColor(0xffdddddd);
                b.setButtonTintList(ColorStateList.valueOf(0xff4ca9e1)); b.setTextSize(14);
                b.setEnabled(!StudioPhoneCapture.running); sources.addView(b);
            }
            sources.check(6000+phoneCaptureMode);
            sources.setOnCheckedChangeListener((g,id)-> phoneCaptureMode=id-6000);
            panel.addView(sources);
            TextView pick = studioSettingsButton("Choose apps", ()->{dialog.dismiss(); selectPhoneApps();});
            pick.setEnabled(!StudioPhoneCapture.running); panel.addView(pick);
            TextView gainLabel = studioText("Send gain: "+phoneGainDb+" dB",14,0xffdddddd);
            gainLabel.setPadding(0,studioDp(12),0,0); panel.addView(gainLabel);
            SeekBar gain = new SeekBar(this); gain.setMax(72); gain.setProgress(phoneGainDb+60);
            gain.setProgressTintList(ColorStateList.valueOf(0xff4ca9e1)); panel.addView(gain);
            gain.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
                public void onProgressChanged(SeekBar s,int v,boolean user){phoneGainDb=v-60;gainLabel.setText("Send gain: "+phoneGainDb+" dB");applyPhoneMix();}
                public void onStartTrackingTouch(SeekBar s){} public void onStopTrackingTouch(SeekBar s){}
            });
            String[] effects={"Mute phone audio","Mono (sum L/R)","High-pass 80 Hz","Low-pass 8 kHz","Compressor"};
            boolean[] values={phoneMute,phoneMono,phoneHighpass,phoneLowpass,phoneCompressor};
            for(int i=0;i<effects.length;i++){
                final int index=i; CheckBox b=new CheckBox(this); b.setText(effects[i]); b.setTextSize(14); b.setTextColor(0xffdddddd);
                b.setButtonTintList(ColorStateList.valueOf(0xff4ca9e1)); b.setChecked(values[i]); panel.addView(b);
                b.setOnCheckedChangeListener((v,on)->{switch(index){case 0:phoneMute=on;break;case 1:phoneMono=on;break;case 2:phoneHighpass=on;break;case 3:phoneLowpass=on;break;case 4:phoneCompressor=on;break;}applyPhoneMix();});
            }
            panel.addView(studioText("Independent send path. Main Send Mute still mutes the entire outgoing mix. For stereo, select Send Stereo in SonoBus. Stop sharing to change sources.",12,0xffaaaaaa));
            panel.addView(studioSettingsButton(StudioPhoneCapture.running?"Stop sharing":"Start sharing",()->{
                dialog.dismiss();
                if(StudioPhoneCapture.running) stopService(new Intent(this,StudioPhoneCapture.class));
                else requestPhoneCapture();
            }));
            panel.addView(studioSettingsButton("Close",dialog::dismiss));
            ScrollView scroll=new ScrollView(this);scroll.addView(panel);dialog.setContentView(scroll);dialog.show();
            Window win=dialog.getWindow();
            if(win!=null){win.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));win.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);win.setDimAmount(0.55f);
                int width=Math.min(getResources().getDisplayMetrics().widthPixels-studioDp(24),studioDp(440));
                int height=Math.min(getResources().getDisplayMetrics().heightPixels-studioDp(64),studioDp(700));
                panel.measure(View.MeasureSpec.makeMeasureSpec(width,View.MeasureSpec.EXACTLY),View.MeasureSpec.makeMeasureSpec(0,View.MeasureSpec.UNSPECIFIED));
                win.setLayout(width,Math.min(height,panel.getMeasuredHeight()));}
            meterHandler.post(meter);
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
