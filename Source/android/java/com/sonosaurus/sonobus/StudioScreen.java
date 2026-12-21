// SPDX-License-Identifier: GPL-3.0-or-later
package com.sonosaurus.sonobus;

import android.graphics.*;
import android.hardware.display.*;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.os.*;
import android.util.DisplayMetrics;
import android.view.Display;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;

// Keep a single virtual display for the lifetime of one consent token.
// Frame conversion is isolated from the real-time audio and UI threads.
final class StudioScreen implements DisplayManager.DisplayListener {
    private final StudioPhoneCapture service;
    private final StudioVideo owner;
    private final MediaProjection projection;
    private final DisplayManager displays;
    private final HandlerThread worker=new HandlerThread("StudioScreen");
    private final int limit;
    private VirtualDisplay display;
    private volatile ImageReader reader;
    private Bitmap padded,output;
    private Canvas canvas;
    private ByteBuffer scratch;
    private long last;
    private int w,h;
    private final ByteArrayOutputStream encoded=new ByteArrayOutputStream(160000);

    StudioScreen(StudioPhoneCapture service,StudioVideo owner,MediaProjection projection,int quality){
        this.service=service;this.owner=owner;this.projection=projection;
        displays=service.getSystemService(DisplayManager.class);
        limit=quality<=480?854:1280;
    }
    void start(){
        worker.start();
        configure();
        displays.registerDisplayListener(this,new Handler(Looper.getMainLooper()));
    }
    @Override public void onDisplayAdded(int id){}
    @Override public void onDisplayRemoved(int id){}
    @Override public void onDisplayChanged(int id){
        if(id==Display.DEFAULT_DISPLAY && display!=null){
            try{configure();}catch(RuntimeException e){service.stopSelf();}
        }
    }
    private void configure(){
        DisplayMetrics dm=new DisplayMetrics();
        displays.getDisplay(Display.DEFAULT_DISPLAY).getRealMetrics(dm);
        float scale=Math.min(1f,limit/(float)Math.max(dm.widthPixels,dm.heightPixels));
        int width=Math.max(2,(int)(dm.widthPixels*scale)&~1),height=Math.max(2,(int)(dm.heightPixels*scale)&~1);
        if(width==w && height==h)return;
        w=width;h=height;
        ImageReader old=reader;
        reader=ImageReader.newInstance(w,h,PixelFormat.RGBA_8888,3);
        reader.setOnImageAvailableListener(this::frame,new Handler(worker.getLooper()));
        if(display==null){
            display=projection.createVirtualDisplay("SonoBus Studio",w,h,dm.densityDpi,
                    DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,reader.getSurface(),null,null);
            if(display==null)throw new IllegalStateException("No projection display");
        }else{
            display.resize(w,h,dm.densityDpi);
            display.setSurface(reader.getSurface());
        }
        if(old!=null)new Handler(worker.getLooper()).post(old::close);
    }
    private void frame(ImageReader source){
        if(source!=reader)return;
        try(Image img=source.acquireLatestImage()){
            long now=SystemClock.elapsedRealtime();
            if(img==null || now-last<65)return;
            last=now;
            Image.Plane plane=img.getPlanes()[0];
            int stride=plane.getRowStride()/4,width=img.getWidth(),height=img.getHeight();
            if(padded==null || padded.getWidth()!=stride || padded.getHeight()!=height || output.getWidth()!=width){
                padded=Bitmap.createBitmap(stride,height,Bitmap.Config.ARGB_8888);
                output=Bitmap.createBitmap(width,height,Bitmap.Config.ARGB_8888);
                canvas=new Canvas(output);
            }
            ByteBuffer buffer=plane.getBuffer();
            if(buffer.remaining()<padded.getByteCount()){
                if(scratch==null || scratch.capacity()!=padded.getByteCount())
                    scratch=ByteBuffer.allocateDirect(padded.getByteCount());
                scratch.clear();scratch.put(buffer);scratch.rewind();buffer=scratch;
            }
            padded.copyPixelsFromBuffer(buffer);
            canvas.drawBitmap(padded,0,0,null);
            encoded.reset();
            if(output.compress(Bitmap.CompressFormat.JPEG,78,encoded) && source==reader)
                owner.frame(encoded.toByteArray());
        }catch(RuntimeException e){if(source==reader)service.stopSelf();}
    }
    void close(){
        displays.unregisterDisplayListener(this);
        if(display!=null){display.release();display=null;}
        ImageReader old=reader;reader=null;
        if(old!=null)new Handler(worker.getLooper()).post(old::close);
        worker.quitSafely();
    }
}
