// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <atomic>
#include <cstdint>
#include <cmath>
namespace StudioVisualizer {
// One audio producer, one UI consumer. No allocations, locks, or UI calls on the audio thread.
class Tap {
public:
    struct Frame { float l,r,rate; uint32_t token; };
    static Tap& instance(int slot=0){static Tap taps[7];return taps[juce::jlimit(0,6,slot)];}
    static uint64_t nextPeerId(){static std::atomic<uint64_t> id{1};return id.fetch_add(1);}
    void selectPeer(uint64_t id){peer.store(id,std::memory_order_release);}
    bool matchesPeer(uint64_t id)const{return id!=0&&peer.load(std::memory_order_acquire)==id;}
    uint32_t select(int source) {
        auto next=(selection.load(std::memory_order_relaxed)+8u)&~7u;
        next|=(uint32_t)source;
        read.store(write.load(std::memory_order_acquire),std::memory_order_release);
        selection.store(next,std::memory_order_release);
        return next;
    }
    // Existing processor taps fan out to independent dashboard slots. Each
    // slot retains a single producer and single consumer with bounded storage.
    void push(int source,const juce::AudioBuffer<float>& b,int n,double rate,int channels) noexcept {
        for(int i=0;i<6;++i) instance(i).pushOne(source,b,n,rate,channels);
    }
    void pushOne(int source,const juce::AudioBuffer<float>& b,int n,double rate,int channels) noexcept {
        auto token=selection.load(std::memory_order_acquire);
        if((token&7u)!=(uint32_t)source)return;
        channels=juce::jmin(channels,b.getNumChannels());
        if(channels<1||rate<=0)return;
        n=juce::jmin(n,b.getNumSamples());
        auto w=write.load(std::memory_order_relaxed),r=read.load(std::memory_order_acquire);
        auto* left=b.getReadPointer(0);
        auto* right=channels>1?b.getReadPointer(1):left;
        for(int i=0;i<n && w-r<capacity;++i,++w){
            auto x=left[i],y=right[i];
            frames[w&mask]={std::isfinite(x)?x:0.f,std::isfinite(y)?y:0.f,(float)rate,token};
        }
        write.store(w,std::memory_order_release);
    }
    template<typename F> int drain(uint32_t token,F f) {
        auto w=write.load(std::memory_order_acquire),r=read.load(std::memory_order_relaxed);
        if(w-r>8192)r=w-8192;
        int count=0;
        for(;r!=w;++r){const auto& x=frames[r&mask];if(x.token==token){f(x);++count;}}
        read.store(r,std::memory_order_release);return count;
    }
private:
    static constexpr uint32_t capacity=16384,mask=capacity-1;
    Frame frames[capacity]{};
    std::atomic<uint32_t> write{0},read{0},selection{0};
    std::atomic<uint64_t> peer{0};
};
}
#endif
