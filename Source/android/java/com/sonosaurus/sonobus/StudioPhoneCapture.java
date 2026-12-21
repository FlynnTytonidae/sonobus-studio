// SPDX-License-Identifier: GPLv3-or-later
package com.sonosaurus.sonobus;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.media.*;
import android.media.projection.*;
import android.os.*;

public class StudioPhoneCapture extends Service {
    static volatile boolean running=false;
    static volatile String status="Not sharing";
    static volatile float gain=1f, peak=0f;
    static volatile boolean muted=false,mono=false,highpass=false,lowpass=false,compressor=false;
    private volatile boolean reading;
    private MediaProjection projection;
    private AudioRecord recorder;
    private Thread reader;
    private final Handler main=new Handler(Looper.getMainLooper());
    private boolean stopping;
    private StudioScreen screen;
    private static StudioPhoneCapture current;
    private StudioVideo owner;
    static boolean isScreenActive(){ return current!=null && current.screen!=null; }
    static boolean stopMixerAudio(){
        if(!isScreenActive())return false;
        current.stopSound();
        if(current.owner!=null)current.owner.soundState();
        return true;
    }
    static boolean startMixerAudio(StudioVideo video,int id){
        if(!isScreenActive() || current.owner!=video || running)return false;
        try {
            current.startSound(id==0?0:id==1?1:2,new int[]{id});
            return true;
        } catch(Exception e) {
            current.stopSound();
            return false;
        }
    }
    static void endScreen(StudioVideo video){
        if(current!=null && current.owner==video)current.stopSelf();
    }
    private static final String CHANNEL="studio_phone_audio";
    private static final int ID=1557;

    @Override public IBinder onBind(Intent i){return null;}
    @Override public int onStartCommand(Intent intent,int flags,int startId){
        if(intent==null || "stop".equals(intent.getAction())){stopSelf();return START_NOT_STICKY;}
        if(current!=null)return START_NOT_STICKY;
        current=this;
        boolean video=intent.getBooleanExtra("screen",false);
        if(video){
            owner=StudioVideo.pending;
            if(owner==null || owner.session!=intent.getLongExtra("session",-1)){owner=null;stopSelf();return START_NOT_STICKY;}
        }
        if(Build.VERSION.SDK_INT<29){stopSelf();return START_NOT_STICKY;}
        try{
            NotificationManager nm=getSystemService(NotificationManager.class);
            NotificationChannel ch=new NotificationChannel(CHANNEL,"Phone audio sharing",NotificationManager.IMPORTANCE_LOW);
            ch.setSound(null,null);nm.createNotificationChannel(ch);
            PendingIntent stop=PendingIntent.getService(this,700,new Intent(this,StudioPhoneCapture.class).setAction("stop"),PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
            Notification notification=new Notification.Builder(this,CHANNEL)
                    .setSmallIcon(R.drawable.ic_notify).setContentTitle(video?"SonoBus screen capture":"Sharing phone audio")
                    .setContentText(video?"Screen capture active. Use Stop sharing to end it.":"Audio only until stopped").setOngoing(true)
                    .addAction(new Notification.Action.Builder(R.drawable.studio_hangup,"Stop sharing",stop).build()).build();
            startForeground(ID,notification,ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
            Intent data=intent.getParcelableExtra("projection");
            MediaProjectionManager manager=(MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);
            projection=manager.getMediaProjection(intent.getIntExtra("result",0),data);
            if(projection==null)throw new IllegalStateException("Capture not authorized");
            projection.registerCallback(new MediaProjection.Callback(){@Override public void onStop(){status="Sharing ended by Android";stopSelf();}},main);
            if(video){
                screen=new StudioScreen(this,owner,projection,intent.getIntExtra("quality",720));
                screen.start();
                owner.screenReady();
            }else startSound(intent.getIntExtra("mode",1),intent.getIntArrayExtra("uids"));
        }catch(Exception e){
            status="Could not share: "+e.getClass().getSimpleName();
            android.util.Log.w("SonoBus","Capture failed",e);
            SonoBusActivity.setPhoneActive(false);
            stopSelf();
        }
        return START_NOT_STICKY;
    }
    private void startSound(int mode,int[] uids){
            AudioPlaybackCaptureConfiguration.Builder config=new AudioPlaybackCaptureConfiguration.Builder(projection);
            config.addMatchingUsage(AudioAttributes.USAGE_MEDIA).addMatchingUsage(AudioAttributes.USAGE_GAME);

            if(mode!=1)config.addMatchingUsage(AudioAttributes.USAGE_UNKNOWN);
            if(mode==2){
                int selected=0;
                if(uids!=null)for(int uid:uids)if(uid!=android.os.Process.myUid()){config.addMatchingUid(uid);selected++;}
                if(selected==0)throw new IllegalStateException("No selected app");
            }else{
                config.excludeUid(android.os.Process.myUid());
                for(String other:new String[]{"com.sonosaurus.sonobus","com.sonosaurus.sonobus.studio","com.sonosaurus.sonobus.studio.video"})
                try{int uid=getPackageManager().getApplicationInfo(other,0).uid;
                    if(uid!=android.os.Process.myUid())config.excludeUid(uid);}catch(Exception ignored){}
            }
            AudioFormat fmt=new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(48000).setChannelMask(AudioFormat.CHANNEL_IN_STEREO).build();
            int min=AudioRecord.getMinBufferSize(48000,AudioFormat.CHANNEL_IN_STEREO,AudioFormat.ENCODING_PCM_16BIT);
            recorder=new AudioRecord.Builder().setAudioFormat(fmt).setBufferSizeInBytes(Math.max(7680,min*2))
                    .setAudioPlaybackCaptureConfig(config.build()).build();
            if(recorder.getState()!=AudioRecord.STATE_INITIALIZED)throw new IllegalStateException("AudioRecord unavailable");
            recorder.startRecording();
            if(recorder.getRecordingState()!=AudioRecord.RECORDSTATE_RECORDING)throw new IllegalStateException("AudioRecord failed");
            running=true;reading=true;status="Sharing phone audio";
            SonoBusActivity.setPhoneActive(true);
            final AudioRecord source=recorder;
            reader=new Thread(()->capture(source),"StudioPhoneAudio");reader.start();
    }
    private void capture(AudioRecord source){
        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_AUDIO);
        short[] data=new short[1920];
        float[] prev=new float[2],hp=new float[2],lp=new float[2];
        float env=0f, smoothGain=0f;
        final float hpa=(float)Math.exp(-2*Math.PI*80/48000);
        final float lpa=(float)Math.exp(-2*Math.PI*8000/48000);
        try{
            while(reading && source==recorder){
                int n=source.read(data,0,data.length,AudioRecord.READ_BLOCKING);
                if(n<=0){if(reading){status="Capture stopped ("+n+")";main.post(()->{if(source==recorder){if(screen!=null)stopMixerAudio();else stopSelf();}});}break;}
                n-=n%2;
                float blockPeak=0;
                for(int i=0;i<n;i+=2){
                    float l=data[i]/32768f,r=data[i+1]/32768f;
                    if(mono){l=r=(l+r)*0.5f;}
                    float hl=hpa*(hp[0]+l-prev[0]),hr=hpa*(hp[1]+r-prev[1]);
                    prev[0]=l;prev[1]=r;hp[0]=hl;hp[1]=hr;
                    if(highpass){l=hl;r=hr;}
                    lp[0]=lpa*lp[0]+(1-lpa)*l;lp[1]=lpa*lp[1]+(1-lpa)*r;
                    if(lowpass){l=lp[0];r=lp[1];}
                    float target=muted?0:gain;smoothGain+=0.003f*(target-smoothGain);
                    l*=smoothGain;r*=smoothGain;
                    float p=Math.max(Math.abs(l),Math.abs(r));env+=(p>env?0.01f:0.0004f)*(p-env);
                    float cg=compressor&&env>0.25f?(float)Math.pow(0.25f/env,0.75):1;
                    l=Math.max(-0.98f,Math.min(0.98f,l*cg));r=Math.max(-0.98f,Math.min(0.98f,r*cg));
                    blockPeak=Math.max(blockPeak,Math.max(Math.abs(l),Math.abs(r)));
                    data[i]=(short)(l*32767);data[i+1]=(short)(r*32767);
                }
                peak=blockPeak;
                if(reading)SonoBusActivity.pushPhoneSamples(data,n);
            }
        }catch(RuntimeException e){if(reading){status="Audio sharing interrupted";main.post(()->{if(source==recorder){if(screen!=null)stopMixerAudio();else stopSelf();}});}}
    }
    private void stopSound(){
        reading=false;
        SonoBusActivity.setPhoneActive(false);
        if(recorder!=null){try{recorder.stop();}catch(Exception ignored){}}
        if(reader!=null){try{reader.join(300);}catch(InterruptedException ignored){Thread.currentThread().interrupt();}}
        if(recorder!=null){recorder.release();recorder=null;}
        reader=null;
        running=false;peak=0;
        if(status.equals("Sharing phone audio"))status="Not sharing";
    }
    @Override public void onDestroy(){
        if(stopping)return;stopping=true;
        if(current==this)current=null;
        if(screen!=null){screen.close();screen=null;}
        stopSound();
        if(projection!=null){projection.stop();projection=null;}
        if(owner!=null){owner.screenEnded();owner=null;}
        stopForeground(true);super.onDestroy();
    }
}
