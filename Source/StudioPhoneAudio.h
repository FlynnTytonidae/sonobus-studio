// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#include "EffectParams.h"
#include <cmath>
#if JUCE_ANDROID
#include <atomic>
#include <cstdint>
namespace juce {
class StudioPhoneAudio {
public:
    static StudioPhoneAudio& instance() { static StudioPhoneAudio audio; return audio; }
    std::atomic<float> gain{1.0f}, monitor{0.0f};
    std::atomic<bool> sendEnabled{true}, muted{false};
private:
    std::atomic<bool> capturePending{false};
public:
    std::atomic<int> effects{0}, destStart{0}, destCount{2};
    std::atomic<float> delayMs{0.0f};
    std::atomic<bool> delayEnabled{false};
    std::atomic<float> threshold{-16.0f}, ratio{2.0f}, attack{10.0f}, release{80.0f}, makeup{0.0f};
    std::atomic<bool> autoMakeup{true};
    SonoAudio::CompressorParams getCompressor() const {
        SonoAudio::CompressorParams p;
        p.enabled=(effects.load()&8)!=0;
        p.thresholdDb=threshold.load(); p.ratio=ratio.load(); p.attackMs=attack.load();
        p.releaseMs=release.load(); p.makeupGainDb=makeup.load(); p.automakeupGain=autoMakeup.load();
        return p;
    }
    void setCompressor(SonoAudio::CompressorParams& p) {
        if(p.automakeupGain) p.makeupGainDb=juce::jmax(0.0f,-0.5f*p.thresholdDb*(1.0f-1.0f/p.ratio));
        threshold.store(p.thresholdDb); ratio.store(p.ratio); attack.store(p.attackMs);
        release.store(p.releaseMs); makeup.store(p.makeupGainDb); autoMakeup.store(p.automakeupGain);
        int f=effects.load(); effects.store(p.enabled?f|8:f&~8);
    }
    bool isActive() const { return active.load(std::memory_order_acquire); }
    void setCapturePending(bool on) { capturePending.store(on,std::memory_order_release); }
    bool keepsAudioRunning() const {
        return capturePending.load(std::memory_order_acquire)||isActive();
    }
    void setActive(bool on) {
        active.store(on,std::memory_order_release);
        generation.fetch_add(1,std::memory_order_release);
        // Publish the active state before clearing the permission/startup hold.
        setCapturePending(false);
    }
    void push(const short* data,int frames) {
        if (!active.load(std::memory_order_acquire)) return;
        auto w=write.load(std::memory_order_relaxed);
        auto r=read.load(std::memory_order_acquire);
        for(int i=0;i<frames && w-r<capacity;++i,++w){
            left[w & mask]=data[i*2]/32768.0f;
            right[w & mask]=data[i*2+1]/32768.0f;
        }
        write.store(w,std::memory_order_release);
    }
    void render(AudioBuffer<float>& b,int count,double rate) {
        b.clear(0,count);
        auto w=write.load(std::memory_order_acquire);
        auto r=read.load(std::memory_order_relaxed);
        auto g=generation.load(std::memory_order_acquire);
        if(g!=lastGeneration || !active.load(std::memory_order_acquire)){
            lastGeneration=g; read.store(w,std::memory_order_release); phase=0; primed=false; smoothedGain=0; compEnvelope=0; return;
        }
        if(rate<=0 || b.getNumChannels()<2) {read.store(w,std::memory_order_release);return;}
        if(w-r>9600){r=w-4800;phase=0;primed=false;}
        double step=48000.0/rate;
        // Small adaptive correction to keep independent hardware clocks aligned.
        step *= 1.0 + jlimit(-0.004,0.004,((double)(w-r)-4800.0)/1200000.0);
        if(!primed){if(w-r<(uint64_t)jmax(2400.0,count*step+2.0))return;primed=true;}
        auto* l=b.getWritePointer(0);
        auto* rr=b.getWritePointer(1);
        float target=muted.load()?0.0f:gain.load();
        auto cp=getCompressor();
        float t=Decibels::decibelsToGain(cp.thresholdDb);
        float exponent=1.0f-1.0f/jmax(1.0f,cp.ratio);
        float ac=(float)std::exp(-1.0/(rate*0.001*jmax(1.0f,cp.attackMs)));
        float rc=(float)std::exp(-1.0/(rate*0.001*jmax(1.0f,cp.releaseMs)));
        float mg=Decibels::decibelsToGain(cp.makeupGainDb);
        if(!cp.enabled) compEnvelope=0;
        for(int i=0;i<count;++i){
            if(w-r<2){primed=false;phase=0;break;}
            float frac=(float)phase;
            float x=left[r&mask]+frac*(left[(r+1)&mask]-left[r&mask]);
            float y=right[r&mask]+frac*(right[(r+1)&mask]-right[r&mask]);
            smoothedGain += 0.005f*(target-smoothedGain);
            x*=smoothedGain; y*=smoothedGain;
            if(cp.enabled) {
                float p=jmax(std::abs(x),std::abs(y));
                float k=p>compEnvelope?ac:rc;
                compEnvelope=k*compEnvelope+(1-k)*p;
                float cg=compEnvelope>t?std::pow(t/compEnvelope,exponent):1.0f;
                x*=cg*mg; y*=cg*mg;
            }
            l[i]=x; rr[i]=y;
            phase+=step;
            auto advance=(uint64_t)phase;
            if(advance>=w-r){r=w;phase=0;primed=false;break;}
            r+=advance;phase-=advance;
        }
        read.store(r,std::memory_order_release);
    }
    void sendTo(const AudioBuffer<float>& src,AudioBuffer<float>& out,int count,int channels) {
        if (!sendEnabled.load() || channels<1 || out.getNumChannels()<1) return;
        if (channels==1 || out.getNumChannels()==1) {
            out.addFrom(0,0,src,0,0,count,0.5f);
            out.addFrom(0,0,src,1,0,count,0.5f);
        } else {
            out.addFrom(0,0,src,0,0,count);
            out.addFrom(1,0,src,1,0,count);
        }
    }
    void monitorTo(const AudioBuffer<float>& src,AudioBuffer<float>& out,int count,int outputs,double rate) {
        int st=destStart.load(), nc=destCount.load();
        outputs=jmin(outputs,out.getNumChannels());
        if (st<0 || st>=outputs) return;
        nc=jmin(nc,outputs-st);
        auto gen=generation.load();
        if (gen!=monitorGeneration || rate!=monitorRate || !isActive()) {
            monitorGeneration=gen; monitorRate=rate; delayFilled=0; monitorPos=0; monitorGain=0;
        }
        if (!isActive()) return;
        float target=monitor.load();
        int delay=delayEnabled.load()?jlimit(0,delayCapacity-1,(int)(delayMs.load()*rate/1000.0)):0;
        auto* l=out.getWritePointer(st);
        auto* r=nc>1?out.getWritePointer(st+1):nullptr;
        auto* x=src.getReadPointer(0);
        auto* y=src.getReadPointer(1);
        for(int i=0;i<count;++i) {
            delayL[monitorPos]=x[i]; delayR[monitorPos]=y[i];
            int at=(monitorPos+delayCapacity-delay)%delayCapacity;
            float dl=delayFilled>=delay?delayL[at]:0.0f;
            float dr=delayFilled>=delay?delayR[at]:0.0f;
            monitorGain+=0.005f*(target-monitorGain);
            if(r){l[i]+=dl*monitorGain;r[i]+=dr*monitorGain;}
            else l[i]+=(dl+dr)*0.5f*monitorGain;
            monitorPos=(monitorPos+1)%delayCapacity;
            if(delayFilled<delayCapacity) ++delayFilled;
        }
    }
private:
    float smoothedGain=0.0f,monitorGain=0.0f,compEnvelope=0.0f;
    static constexpr int delayCapacity=960001; // 5 s at up to 192 kHz
    float delayL[delayCapacity]{},delayR[delayCapacity]{};
    int monitorPos=0,delayFilled=0;
    unsigned monitorGeneration=0;
    double monitorRate=0;
    static constexpr uint64_t capacity=32768,mask=capacity-1;
    float left[capacity]{},right[capacity]{};
    std::atomic<uint64_t> read{0},write{0};
    std::atomic<unsigned> generation{0};
    std::atomic<bool> active{false};
    unsigned lastGeneration=0;
    double phase=0;
    bool primed=false;
};
}
#endif
