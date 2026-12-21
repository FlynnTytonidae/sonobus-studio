// SPDX-License-Identifier: GPL-3.0-or-later
package com.sonosaurus.sonobus;

import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.media.projection.MediaProjectionManager;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.webkit.*;
import android.widget.Toast;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.atomic.AtomicBoolean;

// Only bundled resources are allowed in this WebView. VDO links are parsed as
// configuration by video.js, never navigated to or executed as HTML.
final class StudioVideo {
    static final int CAMERA_REQUEST=4941,SCREEN_REQUEST=4942;
    private static final String ROOT="https://studio-video.invalid/";
    static StudioVideo pending;
    final long session=SystemClock.elapsedRealtimeNanos();
    private final SonoBusActivity activity;
    private final Dialog dialog;
    private final WebView web;
    private final String css;
    private final Handler main=new Handler(Looper.getMainLooper());
    private final Set<Integer> audioApps=new HashSet<>();
    private String group;
    private boolean ready,live,sharing,send=true,muted,asking;
    private volatile boolean closed;
    private int quality;
    private PermissionRequest camera;
    private volatile byte[] latest;
    private final AtomicBoolean scheduled=new AtomicBoolean();
    StudioVideo(SonoBusActivity a,String css,String group){
        this.css=css;this.group=group;activity=a;
        dialog=new Dialog(a,android.R.style.Theme_Material_NoActionBar);
        Window w=dialog.getWindow();
        w.addFlags(WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED|WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        w.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        web=new WebView(a);
        web.setBackgroundColor(0xff101010);
        WebSettings settings=web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        settings.setMediaPlaybackRequiresUserGesture(false);
        settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        settings.setCacheMode(WebSettings.LOAD_NO_CACHE);
        web.addJavascriptInterface(new Bridge(),"SonoHost");
        web.setWebViewClient(new WebViewClient(){
            @Override public boolean shouldOverrideUrlLoading(WebView v,WebResourceRequest r){return true;}
            @Override public WebResourceResponse shouldInterceptRequest(WebView v,WebResourceRequest r){
                String url=r.getUrl().toString();
                if(url.startsWith("https://turnservers.vdo.ninja/"))return null;
                if(url.startsWith(ROOT) && !closed){
                    String path=r.getUrl().getPath();
                    try{
                        if("/".equals(path))return asset("index.html","text/html");
                        if("/appearance.css".equals(path))return bytes(css.getBytes(StandardCharsets.UTF_8),"text/css");
                        if("/video.css".equals(path))return asset("video.css","text/css");
                        if("/sdk.js".equals(path))return asset("vdoninja-sdk.min.js","text/javascript");
                        if("/video.js".equals(path))return asset("video.js","text/javascript");
                        if("/mixer.ttf".equals(path))return asset("mixer.ttf","font/ttf");
                        if("/notices.txt".equals(path))return asset("notices.txt","text/plain");
                        if("/frame".equals(path)){
                            byte[] data=latest;
                            if(data!=null)return bytes(data,"image/jpeg");
                        }
                    }catch(IOException ignored){}
                }
                return new WebResourceResponse("text/plain","utf-8",404,"Not Found",null,null);
            }
            @Override public boolean onRenderProcessGone(WebView v,RenderProcessGoneDetail detail){
                close();return true;
            }
        });
        web.setWebChromeClient(new WebChromeClient(){
            @Override public void onPermissionRequest(PermissionRequest p){
                if(closed || camera!=null || !"https".equals(p.getOrigin().getScheme())
                    || !"studio-video.invalid".equals(p.getOrigin().getAuthority())
                    || !Arrays.asList(p.getResources()).contains(PermissionRequest.RESOURCE_VIDEO_CAPTURE)){
                    p.deny();return;
                }
                camera=p;
                if(a.checkSelfPermission(android.Manifest.permission.CAMERA)==PackageManager.PERMISSION_GRANTED) cameraResult(true);
                else a.requestPermissions(new String[]{android.Manifest.permission.CAMERA},CAMERA_REQUEST);
            }
            @Override public void onPermissionRequestCanceled(PermissionRequest p){if(camera==p)camera=null;}
        });
        dialog.setContentView(web);
        dialog.setOnDismissListener(d->close());
    }
    private WebResourceResponse asset(String name,String type)throws IOException{
        return new WebResourceResponse(type,type.startsWith("text/")?"utf-8":null,activity.getAssets().open(name));
    }
    private WebResourceResponse bytes(byte[] data,String type){
        return new WebResourceResponse(type,type.startsWith("text/")?"utf-8":null,200,"OK",
                Collections.singletonMap("Cache-Control","no-store"),new ByteArrayInputStream(data));
    }
    void show(){
        dialog.show();dialog.getWindow().setLayout(-1,-1);web.loadUrl(ROOT);
    }
    void cameraResult(boolean ok){
        PermissionRequest p=camera;camera=null;
        if(p!=null){
            if(ok && !closed)p.grant(new String[]{PermissionRequest.RESOURCE_VIDEO_CAPTURE});
            else p.deny();
        }
    }
    private void evaluate(String js){
        if(!closed)web.evaluateJavascript(js,null);
    }
    private void post(String payload){
        if(ready)evaluate("window.sonoMessage("+payload+")");
    }
    private void unavailable(){post("{kind:'unavailable'}");}
    void state(String name,boolean isMuted,boolean sending){
        if(closed)return;
        if(!group.isEmpty()&&!name.equals(group)){close();return;}
        group=name;muted=isMuted;send=sending;soundState();
    }
    void soundState(){
        boolean active=StudioPhoneCapture.running;
        post("{kind:'state',group:"+JSONObject.quote(group)+",active:"+active+",busy:"+active+
            ",owned:"+(active&&sharing)+",send:"+send+",muted:"+muted+"}");
        if(sharing&&!active)activity.videoPending(true);
    }
    private void apps(){
        Intent launch=new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        PackageManager pm=activity.getPackageManager();
        TreeMap<String,Integer> choices=new TreeMap<>(String.CASE_INSENSITIVE_ORDER);
        for(ResolveInfo app:pm.queryIntentActivities(launch,0)){
            if(app.activityInfo==null||app.activityInfo.applicationInfo==null)continue;
            int uid=app.activityInfo.applicationInfo.uid;
            if(uid==android.os.Process.myUid()||app.activityInfo.packageName.startsWith("com.sonosaurus.sonobus"))continue;
            choices.put(app.loadLabel(pm).toString(),uid);
        }
        audioApps.clear();
        JSONArray items=new JSONArray();
        try{
            items.put(new JSONObject().put("id",1).put("name","Media and games"));
            for(Map.Entry<String,Integer> e:choices.entrySet()){
                audioApps.add(e.getValue());
                items.put(new JSONObject().put("id",e.getValue()).put("name",e.getKey()));
            }
        }catch(JSONException ignored){}
        post("{kind:'apps',items:"+items+"}");
    }
    private void requestScreen(int q){
        if(asking || sharing)return;
        if(Build.VERSION.SDK_INT<29){screenError("Screen sharing requires Android 10 or newer.");return;}
        if(StudioPhoneCapture.running){screenError("Stop the current Phone Audio capture first. Then select sound here.");return;}
        asking=true;quality=q;activity.videoPending(true);
        try{
            MediaProjectionManager mgr=activity.getSystemService(MediaProjectionManager.class);
            activity.startActivityForResult(mgr.createScreenCaptureIntent(),SCREEN_REQUEST);
        }catch(RuntimeException e){screenError("Android could not open screen capture.");}
    }
    void captureResult(int result,Intent data){
        if(!asking || closed)return;
        if(result!=Activity.RESULT_OK || data==null){screenError("Screen selection cancelled.");return;}
        pending=this;
        Intent i=new Intent(activity,StudioPhoneCapture.class).putExtra("screen",true)
            .putExtra("quality",quality).putExtra("session",session).putExtra("result",result).putExtra("projection",data);
        try{activity.startForegroundService(i);}
        catch(RuntimeException e){screenError("Android did not start screen capture.");}
    }
    // Android may stop sending buffers for a stationary app. Refresh a
    // static frame so a viewer joining later also gets a picture.
    private long lastFrameTime;
    private final Runnable refreshFrame=new Runnable(){
        @Override public void run(){
            if(closed || !sharing)return;
            if(live && latest!=null && SystemClock.elapsedRealtime()-lastFrameTime>=900)
                evaluate("window.sonoFrame()");
            main.postDelayed(this,1000);
        }
    };
    void screenReady(){
        if(closed||!asking){StudioPhoneCapture.endScreen(this);return;}
        pending=null;asking=false;sharing=true;
        main.postDelayed(refreshFrame,1000);
        post("{kind:'screen-ready'}");
    }
    void frame(byte[] frame){
        if(closed)return;
        latest=frame;
        if(scheduled.compareAndSet(false,true))main.post(()->{
            scheduled.set(false);
            lastFrameTime=SystemClock.elapsedRealtime();
            if(sharing)evaluate("window.sonoFrame()");
        });
    }
    private void screenError(String msg){
        if(pending==this)pending=null;
        if(asking)activity.videoPending(false);
        asking=false;
        post("{kind:'screen-error',reason:"+JSONObject.quote(msg)+"}");
    }
    void screenEnded(){
        if(closed)return;
        if(pending==this)pending=null;
        if(asking)screenError("Screen capture could not start.");
        if(sharing)post("{kind:'screen-stopped'}");
        main.removeCallbacks(refreshFrame);
        sharing=false;live=false;latest=null;
        activity.videoPending(false);soundState();
    }
    private void endScreen(){
        live=false;
        if(pending==this)pending=null;
        if(asking||sharing)activity.videoPending(false);
        main.removeCallbacks(refreshFrame);
        asking=false;sharing=false;latest=null;
        StudioPhoneCapture.endScreen(this);
    }
    public final class Bridge {
        @JavascriptInterface public void postMessage(String command) {
            if(command!=null && command.length()<2048)main.post(()->{
                if(!closed && ROOT.equals(web.getUrl()))receive(command);
            });
        }
    }
    private void receive(String command){
        if("ready".equals(command)){ready=true;soundState();}
        else if("apps".equals(command))apps();
        else if("close".equals(command))close();
        else if(command.startsWith("screen-pick:"))requestScreen(command.endsWith(":480")?480:720);
        else if("screen-live".equals(command))live=sharing;
        else if("screen-end".equals(command))endScreen();
        else if("toggle-send".equals(command)&&live && StudioPhoneCapture.running){
            send=!send;activity.videoSend(send);soundState();
        }else if("stop-audio".equals(command)&&sharing)StudioPhoneCapture.stopMixerAudio();
        else if(command.startsWith("audio:")){
            int id;
            try{id=Integer.parseInt(command.substring(6));}catch(Exception e){unavailable();return;}
            if(!live||!sharing||!(id==0||id==1||audioApps.contains(id))||
                    activity.checkSelfPermission(android.Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED||
                    !StudioPhoneCapture.startMixerAudio(this,id)){
                unavailable();return;
            }
            send=true;activity.videoSend(true);soundState();
        }else if(command.startsWith("copy:https://vdo.ninja/?")){
            activity.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("SonoBus Video",command.substring(5)));
        }
    }
    void close(){
        if(closed)return;
        closed=true;cameraResult(false);endScreen();
        if(activity.video==this)activity.video=null;
        dialog.dismiss();
        web.removeJavascriptInterface("SonoHost");
        if(web.getParent() instanceof ViewGroup)((ViewGroup)web.getParent()).removeView(web);
        web.destroy();
    }
}
