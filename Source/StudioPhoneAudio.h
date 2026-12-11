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
    void mix(AudioBuffer<float>& b,int count,int channels,double rate,bool send) {
        auto w=write.load(std::memory_order_acquire);
        auto r=read.load(std::memory_order_relaxed);
        auto g=generation.load(std::memory_order_acquire);
        if(g!=lastGeneration || !active.load(std::memory_order_acquire)){
            lastGeneration=g; read.store(w,std::memory_order_release); phase=0; primed=false; return;
        }
        if(rate<=0 || channels<1 || b.getNumChannels()<1) {read.store(w,std::memory_order_release);return;}
        if(w-r>9600){r=w-4800;phase=0;primed=false;}
        double step=48000.0/rate;
        // Small adaptive correction to keep independent hardware clocks aligned.
        step *= 1.0 + jlimit(-0.004,0.004,((double)(w-r)-4800.0)/1200000.0);
        if(!primed){if(w-r<(uint64_t)jmax(2400.0,count*step+2.0))return;primed=true;}
        auto* l=b.getWritePointer(0);
        auto* rr=channels>=2 && b.getNumChannels()>=2 ? b.getWritePointer(1):nullptr;
        for(int i=0;i<count;++i){
            if(w-r<2){primed=false;phase=0;break;}
            float frac=(float)phase;
            float x=left[r&mask]+frac*(left[(r+1)&mask]-left[r&mask]);
            float y=right[r&mask]+frac*(right[(r+1)&mask]-right[r&mask]);
            if(send){if(rr){l[i]+=x;rr[i]+=y;}else l[i]+=(x+y)*0.5f;}
            phase+=step;
            auto advance=(uint64_t)phase;
            if(advance>=w-r){r=w;phase=0;primed=false;break;}
            r+=advance;phase-=advance;
        }
        read.store(r,std::memory_order_release);
    }
private:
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
