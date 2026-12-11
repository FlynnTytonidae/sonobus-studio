// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <atomic>
#include <cstdint>
namespace juce {
class StudioPhoneAudio {
public:
    static StudioPhoneAudio& instance() { static StudioPhoneAudio audio; return audio; }
    std::atomic<float> gain{1.0f}, monitor{0.0f}, pan{0.0f};
    std::atomic<bool> sendEnabled{true}, muted{false};
    std::atomic<int> effects{0}, delayMs{0}, destStart{0}, destCount{2};
    bool isActive() const { return active.load(std::memory_order_acquire); }
    void setActive(bool on) {
        active.store(on,std::memory_order_release);
        generation.fetch_add(1,std::memory_order_release);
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
            lastGeneration=g; read.store(w,std::memory_order_release); phase=0; primed=false; smoothedGain=0; return;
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
        float balance=pan.load();
        for(int i=0;i<count;++i){
            if(w-r<2){primed=false;phase=0;break;}
            float frac=(float)phase;
            float x=left[r&mask]+frac*(left[(r+1)&mask]-left[r&mask]);
            float y=right[r&mask]+frac*(right[(r+1)&mask]-right[r&mask]);
            smoothedGain += 0.005f*(target-smoothedGain);
            l[i]=x*smoothedGain*(balance>0.0f?1.0f-balance:1.0f);
            rr[i]=y*smoothedGain*(balance<0.0f?1.0f+balance:1.0f);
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
        int delay=jlimit(0,delayCapacity-1,(int)(delayMs.load()*rate/1000.0));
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
    float smoothedGain=0.0f,monitorGain=0.0f;
    static constexpr int delayCapacity=96001;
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
