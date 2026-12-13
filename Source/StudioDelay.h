// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
namespace StudioDelay {
using namespace juce;
enum Param { TimeMs,Feedback,Mix,Offset,LowCut,HighCut,ModDepth,ModRate,Drive,Count };
enum Mode { Stereo=0,PingPong,Cross };
using Values=std::array<float,Count>;
struct Settings { Values v{{350,35,25,0,120,6500,0,.5f,0}}; int mode=Stereo,division=4; bool sync=false; };
inline float beats(int d){static constexpr float b[]={.125f,.25f,.333333f,.5f,.75f,1.f,1.5f,2.f,3.f,4.f};return b[jlimit(0,9,d)];}
inline Settings preset(int id){
    Settings s;
    switch(id){
    case 2:s.v={{95,14,20,0,160,6800,0,.5f,0}};break;
    case 3:s.v={{420,46,30,0,150,7200,0,.5f,0}};s.mode=PingPong;s.sync=true;s.division=3;break;
    case 4:s.v={{330,55,30,12,180,3300,1.8f,.6f,30}};break;
    case 5:s.v={{350,38,27,0,140,8500,0,.5f,0}};s.sync=true;s.division=4;break;
    case 6:s.v={{24,0,27,14,100,14000,0,.5f,0}};break;
    case 7:s.v={{700,72,38,15,200,4600,3.2f,.3f,10}};s.mode=Cross;break;
    case 8:s.v={{310,52,28,0,300,2600,.7f,.45f,45}};break;
    case 9:s.v={{450,40,26,0,150,9500,0,.5f,0}};s.mode=PingPong;s.sync=true;s.division=5;break;
    case 10:s.v={{160,22,18,8,200,5000,0,.5f,0}};break;
    default:break;
    }
    return s;
}
// Allocation only during device preparation. Separate history for each channel,
// and one shared stereo feedback network per pair. No locks on the audio thread.
class Engine {
    static constexpr int MaxChannels=2;
    struct Line { std::vector<float> data;float low=0,high=0; };
public:
    Engine(){set(Settings{});}
    void set(const Settings& s){
        for(int i=0;i<Count;++i)values[i].store(s.v[i],std::memory_order_relaxed);
        mode.store(jlimit(0,2,s.mode));division.store(jlimit(0,9,s.division));sync.store(s.sync);
    }
    Settings get()const{
        Settings s;for(int i=0;i<Count;++i)s.v[i]=values[i].load(std::memory_order_relaxed);
        s.mode=mode.load();s.division=division.load();s.sync=sync.load();return s;
    }
    void enable(bool on){enabledFlag.store(on);}
    bool enabled()const{return enabledFlag.load();}
    bool needsProcess()const{return enabled()||fade>0.f;}
    void clear(){if(written>0||fade>0.f){resetHistory();fade=0;phase=0;lastChannels=0;}}
    float tempo()const{return bpm.load();}
    float delayMs(const Settings& s)const{return jlimit(1.f,4000.f,s.sync?60000.f/jlimit(30.f,300.f,bpm.load())*beats(s.division):s.v[TimeMs]);}
    void prepare(double rate){
        sr=jlimit(8000.,192000.,rate);
        size=(int)(sr*5.1)+8;
        for(auto& l:lines)l.data.assign(size,0.f);
        pos=0;written=0;lastChannels=0;resetHistory();
        auto s=get();smooth=s.v;time=delayMs(s)*(float)sr*.001f;fade=0;phase=0;
    }
    void process(AudioBuffer<float>& b,int n,int channels,double tempoNow){
        bpm.store((float)jlimit(30.,300.,tempoNow),std::memory_order_relaxed);
        channels=jmin(channels,b.getNumChannels(),MaxChannels);
        n=jmin(n,b.getNumSamples());
        if(size<4||channels<=0||n<=0)return;
        const bool on=enabled();
        if(!on&&fade<=0.f)return;
        auto s=get();
        if(lastChannels!=channels){resetHistory();lastChannels=channels;}
        float* l=b.getWritePointer(0);float* r=channels>1?b.getWritePointer(1):nullptr;
        const float rate=(float)sr,pi=MathConstants<float>::pi;
        const float dt=delayMs(s)*rate*.001f;
        const float timeCoeff=1-std::exp(-1.f/(rate*.045f));
        const float paramCoeff=1-std::exp(-1.f/(rate*.015f));
        const float fadeStep=1.f/(rate*.02f);
        const float lowCoeff=1-std::exp(-2*pi*jlimit(20.f,rate*.43f,s.v[LowCut])/rate);
        const float highCoeff=1-std::exp(-2*pi*jlimit(20.f,rate*.45f,s.v[HighCut])/rate);
        const float phaseStep=2*pi*jlimit(.05f,5.f,s.v[ModRate])/rate;
        for(int i=0;i<n;++i){
            time+=timeCoeff*(dt-time);
            for(int k:{Feedback,Mix,Offset,ModDepth,Drive})smooth[k]+=paramCoeff*(s.v[k]-smooth[k]);
            fade=jlimit(0.f,1.f,fade+(on?fadeStep:-fadeStep));
            float input[2]={l[i],r?r[i]:l[i]},delayed[2]={0,0},filtered[2]={0,0};
            float mod=std::sin(phase)*jlimit(0.f,8.f,smooth[ModDepth])*rate*.001f;
            phase+=phaseStep;if(phase>=2*pi)phase-=2*pi;
            float skew=jlimit(-.25f,.25f,smooth[Offset]*.01f);
            float times[2]={time*(1-skew)+mod,time*(1+skew)-mod};
            for(int ch=0;ch<channels;++ch){
                auto& line=lines[ch];delayed[ch]=read(line,times[ch]);
                line.low+=lowCoeff*(delayed[ch]-line.low);
                float hp=delayed[ch]-line.low;
                line.high+=highCoeff*(hp-line.high);filtered[ch]=line.high;
            }
            float feedback=jlimit(0.f,.92f,smooth[Feedback]*.01f);
            float wet=jlimit(0.f,1.f,smooth[Mix]*.01f)*fade;
            for(int ch=0;ch<channels;++ch){
                float fb=filtered[ch],in=input[ch];
                if(channels==2&&s.mode!=Stereo){
                    fb=s.mode==PingPong?filtered[1-ch]:.25f*filtered[ch]+.75f*filtered[1-ch];
                    if(s.mode==PingPong)in=ch==0?.5f*(input[0]+input[1]):0.f;
                }
                float drive=jlimit(0.f,1.f,smooth[Drive]*.01f);
                float loop=fb*feedback;
                if(drive>.001f){float gain=1+drive*5;loop=(1-drive)*loop+drive*std::tanh(loop*gain)/gain;}
                float write=fade*in+loop*fade;
                lines[ch].data[pos]=std::isfinite(write)?jlimit(-8.f,8.f,write):0.f;
                float out=input[ch]*(1-wet)+filtered[ch]*wet;
                if(ch==0)l[i]=out;else r[i]=out;
            }
            if(++pos==size)pos=0;
            written=jmin(size,written+1);
        }
        if(!on&&fade<=0.f)resetHistory();
    }
private:
    void resetHistory(){written=0;for(auto& l:lines)l.low=l.high=0;}
    float read(const Line& l,float d)const{
        d=jlimit(1.f,(float)(size-2),d);
        if(d+1>written)return 0.f;
        float at=pos-d;if(at<0)at+=size;
        int i=(int)at;return l.data[i]+(l.data[(i+1)%size]-l.data[i])*(at-i);
    }
    std::array<std::atomic<float>,Count> values{};
    std::atomic<int> mode{Stereo},division{4};
    std::atomic<bool> sync{false},enabledFlag{false};
    std::atomic<float> bpm{100};
    std::array<Line,MaxChannels> lines;Values smooth{};
    double sr=48000;int size=0,pos=0,written=0,lastChannels=0;float phase=0,time=1,fade=0;
};
}
#endif
