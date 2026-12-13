// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
namespace StudioModulation {
using namespace juce;
enum Mode { Chorus=0,Flanger,Phaser };
enum Param { Rate,Depth,Delay,Feedback,Mix,Spread,Center,Count };
using Values=std::array<float,Count>;
struct Settings { Values v{{.35f,50,18,8,35,90,1000}}; int mode=Chorus,stages=4; };
inline Settings preset(int id){
    Settings s;
    switch(id){
    case 2:s.v={{.65f,70,22,4,45,150,1000}};break;
    case 3:s.v={{.22f,35,15,0,24,110,1000}};break;
    case 4:s.mode=Flanger;s.v={{.18f,90,3.5f,60,50,45,1000}};break;
    case 5:s.mode=Flanger;s.v={{.45f,70,2.4f,-55,50,150,1000}};break;
    case 6:s.mode=Phaser;s.v={{.35f,75,3,40,50,90,850}};s.stages=4;break;
    case 7:s.mode=Phaser;s.v={{.16f,95,3,55,50,120,1200}};s.stages=8;break;
    case 8:s.v={{1.7f,85,24,15,55,180,1000}};break;
    case 9:s.mode=Flanger;s.v={{.08f,100,5,75,45,0,1000}};break;
    case 10:s.mode=Phaser;s.v={{1.2f,65,3,-35,42,180,650}};s.stages=6;break;
    }return s;
}
class Engine {
    struct Channel {std::vector<float> ring;std::array<float,8> ap{};float last=0;};
public:
    Engine(){set(Settings{});}
    void set(const Settings& s){
        for(int i=0;i<Count;++i)params[i].store(s.v[i],std::memory_order_relaxed);
        mode.store(jlimit(0,2,s.mode));stages.store(jlimit(2,8,s.stages/2*2));
    }
    Settings get()const{Settings s;for(int i=0;i<Count;++i)s.v[i]=params[i].load(std::memory_order_relaxed);s.mode=mode.load();s.stages=stages.load();return s;}
    void enable(bool b){on.store(b);}
    bool enabled()const{return on.load();}
    bool needsProcess()const{return enabled()||fade>0.f;}
    void prepare(double rate){
        sr=jlimit(8000.,192000.,rate);size=(int)(sr*.11)+8;
        for(auto& c:channels)c.ring.assign(size,0.f);
        reset();smooth=get().v;
    }
    void reset(){pos=filled=0;phase=fade=0;lastChannels=0;lastMode=-1;lastStages=0;for(auto& c:channels){c.ap.fill(0);c.last=0;}}
    void clear(){if(lastMode>=0)reset();}
    void process(AudioBuffer<float>& b,int n,int count){
        if(!needsProcess()||size<4)return;
        count=jmin(2,count,b.getNumChannels());n=jmin(n,b.getNumSamples());
        if(count<1||n<1)return;
        auto s=get();bool active=enabled();
        if(lastMode!=s.mode||lastChannels!=count||(s.mode==Phaser&&lastStages!=s.stages)){
            reset();smooth=s.v;lastMode=s.mode;lastChannels=count;lastStages=s.stages;
        }
        const float fs=(float)sr,pi=MathConstants<float>::pi;
        const float alpha=1-std::exp(-1.f/(fs*.025f)),step=1.f/(fs*.025f);
        auto* l=b.getWritePointer(0);auto* r=count==2?b.getWritePointer(1):nullptr;
        for(int i=0;i<n;++i){
            for(int k=0;k<Count;++k)smooth[k]+=alpha*(s.v[k]-smooth[k]);
            fade=jlimit(0.f,1.f,fade+(active?step:-step));
            float feedback=jlimit(-.8f,.8f,smooth[Feedback]*.01f),wet=jlimit(0.f,1.f,smooth[Mix]*.01f)*fade;
            for(int ch=0;ch<count;++ch){
                auto& c=channels[ch];auto* x=ch==0?l:r;float dry=x[i],out=0;
                const float ph=phase+ch*smooth[Spread]*pi/180.f;
                const float wave=std::sin(ph),depth=jlimit(0.f,1.f,smooth[Depth]*.01f);
                if(s.mode==Phaser){
                    float f=jlimit(40.f,fs*.4f,smooth[Center]*std::exp2(wave*depth*2.f));
                    float k=std::tan(pi*f/fs),a=(k-1)/(k+1);
                    float z=dry+feedback*c.last;
                    for(int j=0;j<s.stages;++j){float y=a*z+c.ap[j];c.ap[j]=z-a*y;z=y;}
                    out=z;c.last=jlimit(-8.f,8.f,z);
                }else{
                    float center=s.mode==Chorus?jlimit(8.f,40.f,smooth[Delay]):jlimit(.5f,8.f,smooth[Delay]);
                    float range=s.mode==Chorus?center*.38f*depth:center*.88f*depth;
                    out=read(c,(center+range*wave)*fs*.001f);
                    if(s.mode==Chorus)out=.65f*out+.35f*read(c,(center+range*std::sin(ph+2.094395f))*fs*.001f);
                    float write=dry+feedback*out;
                    c.ring[pos]=std::isfinite(write)?jlimit(-8.f,8.f,write):0.f;
                }
                float y=(1-wet)*dry+wet*out;x[i]=std::isfinite(y)?y:0.f;
            }
            if(++pos==size)pos=0;filled=jmin(size,filled+1);
            phase+=2*pi*jlimit(.03f,8.f,smooth[Rate])/fs;if(phase>=2*pi)phase-=2*pi;
        }
        if(!active&&fade<=0.f)reset();
    }
private:
    float read(const Channel& c,float d)const{
        d=jlimit(1.f,(float)(size-2),d);if(std::ceil(d)>filled)return 0;
        float at=pos-d;if(at<0)at+=size;int i=(int)at;float frac=at-i;
        return frac==0.f?c.ring[i]:c.ring[i]+(c.ring[(i+1)%size]-c.ring[i])*frac;
    }
    std::array<Channel,2> channels;std::array<std::atomic<float>,Count> params{};
    std::atomic<int> mode{Chorus},stages{4};std::atomic<bool> on{false};
    Values smooth{};double sr=48000;int size=0,pos=0,filled=0,lastMode=-1,lastChannels=0,lastStages=0;float phase=0,fade=0;
};
}
#endif
