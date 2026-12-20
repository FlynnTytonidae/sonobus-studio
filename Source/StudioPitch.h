// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
#include <cstdint>
namespace StudioPitch {
using namespace juce;
enum Param { Strength,Retune,Humanize,Mix,Transpose,Reference,Count };
enum Scale { Chromatic,Major,Minor,HarmonicMinor,MajorPentatonic,MinorPentatonic,Dorian,Mixolydian,Custom };
using Values=std::array<float,Count>;
struct Settings { Values v{{80,45,50,100,0,440}};int root=0,scale=Chromatic,range=1,mask=0xfff; };
struct Meter {float hz=0,detected=0,target=0,cents=0,confidence=0;};
inline int scaleMask(int s){
    switch(s){
    case Major:return 0xab5;case Minor:return 0x5ad;case HarmonicMinor:return 0x9ad;
    case MajorPentatonic:return 0x295;case MinorPentatonic:return 0x4a9;
    case Dorian:return 0x6ad;case Mixolydian:return 0x6b5;default:return 0xfff;
    }
}
inline int mask(const Settings& s){return s.scale==Custom?jlimit(1,4095,s.mask):scaleMask(s.scale);}
inline bool allowed(int note,const Settings& s){int pc=((note-s.root)%12+12)%12;return (mask(s)&(1<<pc))!=0;}
inline float nearest(float midi,const Settings& s){
    int center=(int)std::round(midi),best=center;float error=1e9f;
    for(int n=center-12;n<=center+12;++n)if(allowed(n,s)){float d=std::abs(n-midi);if(d<error){error=d;best=n;}}
    return (float)best;
}
inline Settings preset(int id){
    Settings s;
    switch(id){
    case 2:s.v={{65,110,85,100,0,440}};break;
    case 3:s.v={{90,35,55,100,0,440}};break;
    case 4:s.v={{100,8,10,100,0,440}};break;
    case 5:s.v={{100,1,0,100,0,440}};break;
    case 6:s.v={{45,160,95,100,0,440}};break;
    case 7:s.v={{100,3,0,100,0,440}};s.scale=Minor;break;
    case 8:s.v={{80,40,45,100,12,440}};break;
    case 9:s.v={{80,40,45,100,-12,440}};break;
    case 10:s.v={{100,1,0,65,0,440}};break;
    }return s;
}
// YIN-style monophonic detector, downsampled to approximately 12 kHz.
// Two pitch-period-aligned overlapping grains share a single stereo read clock.
// No allocations or mutexes in process(). Bypassed engines add no delay.
class Engine {
    static constexpr int Window=512,Compare=256,MaxLag=252;
    struct Grain {double pos=0;int age=0;};
public:
    Engine(){set(Settings{});}
    void set(const Settings& s){
        for(int i=0;i<Count;++i)params[i].store(s.v[i],std::memory_order_relaxed);
        root.store(jlimit(0,11,s.root));scale.store(jlimit(0,8,s.scale));range.store(jlimit(0,2,s.range));custom.store(jlimit(1,4095,s.mask));
    }
    Settings get()const{Settings s;for(int i=0;i<Count;++i)s.v[i]=params[i].load(std::memory_order_relaxed);s.root=root.load();s.scale=scale.load();s.range=range.load();s.mask=custom.load();return s;}
    void enable(bool b){on.store(b);}
    bool enabled()const{return on.load();}
    bool needsProcess()const{return enabled()||fade>0.f;}
    Meter meter()const{return {meterHz.load(),meterNote.load(),meterTarget.load(),meterCents.load(),meterConfidence.load()};}
    void prepare(double rate){
        sr=jlimit(8000.,192000.,rate);decimation=jmax(1,(int)std::round(sr/12000.));dsRate=(float)sr/decimation;
        size=(int)(sr*.18)+16;hop=jmax(16,(int)(sr*.012));base=(int)(sr*.045);
        for(auto& line:ring)line.assign(size,0.f);
        clear();
    }
    void clear(){
        write=written=dsPos=dsFilled=dsTick=decCount=grainTick=0;decSum=dc=0;fade=voicing=correction=desired=ratioPeriod=0;ready=false;voiced=false;lastChannels=0;
        heldTarget=-999.f;heldFrames=0;nextGrain=0;for(auto& g:grains)g={};
        meterHz.store(0);meterNote.store(0);meterTarget.store(0);meterCents.store(0);meterConfidence.store(0);
    }
    void process(AudioBuffer<float>& b,int n,int channels){
        if(!needsProcess()||size<16)return;
        channels=jmin(channels,b.getNumChannels(),2);n=jmin(n,b.getNumSamples());if(channels<1||n<1)return;
        if(lastChannels!=channels){clear();lastChannels=channels;}
        const auto s=get();const bool active=enabled();
        const float fs=(float)sr,pi=MathConstants<float>::pi;
        const float fadeStep=1.f/(fs*.025f),voiceAlpha=1-std::exp(-1.f/(fs*.012f));
        auto* l=b.getWritePointer(0);auto* r=channels>1?b.getWritePointer(1):nullptr;
        float ratio=std::exp2(correction/12.f);
        for(int i=0;i<n;++i){
            float x[2]={l[i],r?r[i]:l[i]};
            for(int ch=0;ch<channels;++ch)ring[ch][write]=std::isfinite(x[ch])?x[ch]:0.f;
            float mono=.5f*(x[0]+x[1]);if(!std::isfinite(mono))mono=0;
            dc+=.006f*(mono-dc);decSum+=mono-dc;
            if(++decCount>=decimation){
                ds[dsPos]=decSum/decCount;dsPos=(dsPos+1)%Window;dsFilled=jmin(Window,dsFilled+1);decCount=0;decSum=0;
                if(++dsTick>=jmax(64,(int)(dsRate*.016f))){dsTick=0;if(dsFilled==Window)detect(s);}
            }
            if(written>=base+hop*2+4&&!ready){
                double at=wrap(write-base);grains[0]={at,hop};grains[1]={at,0};nextGrain=0;grainTick=0;ready=true;
            }
            if(ready){
                if(grainTick>=hop){
                    auto& old=grains[1-nextGrain];double nominal=wrap(write-base),at=nominal;
                    // Match waveform phase to the surviving grain at the new overlap.
                    if(ratioPeriod>2&&voiced){
                        double delta=old.pos-nominal;if(delta>size*.5)delta-=size;if(delta<-size*.5)delta+=size;
                        at=wrap(nominal+delta-std::round(delta/ratioPeriod)*ratioPeriod);
                    }
                    grains[nextGrain]={at,0};nextGrain=1-nextGrain;grainTick=0;
                }
                float retune=jlimit(1.f,300.f,s.v[Retune]);
                // Humanize is most effective on sustained notes and small deviations.
                retune+=s.v[Humanize]*.8f*jlimit(0.f,1.f,heldFrames/15.f);
                if((i&15)==0){
                    float a=1-std::exp(-16.f/(fs*retune*.001f));
                    correction+=a*(desired-correction);
                    ratio=std::exp2(jlimit(-14.f,14.f,correction)/12.f);
                }
                voicing+=voiceAlpha*((voiced?1.f:0.f)-voicing);
                fade=jlimit(0.f,1.f,fade+(active?fadeStep:-fadeStep));
                float w0=std::sin(pi*jlimit(0.f,1.f,grains[0].age/(2.f*hop)));w0*=w0;
                float w1=std::sin(pi*jlimit(0.f,1.f,grains[1].age/(2.f*hop)));w1*=w1;
                float normal=jmax(.0001f,w0+w1);
                float wet=jlimit(0.f,1.f,s.v[Mix]*.01f)*voicing*jlimit(0.f,1.f,std::abs(correction)*20.f);
                for(int ch=0;ch<channels;++ch){
                    float dry=read(ch,wrap(write-base)),shift=(w0*read(ch,grains[0].pos)+w1*read(ch,grains[1].pos))/normal;
                    float out=x[ch]+fade*((dry+(shift-dry)*wet)-x[ch]);
                    if(ch==0)l[i]=std::isfinite(out)?out:0.f;else r[i]=std::isfinite(out)?out:0.f;
                }
                for(auto& g:grains){g.pos=wrap(g.pos+ratio);++g.age;}++grainTick;
            }
            if(++write==size)write=0;written=jmin(size,written+1);
        }
        meterCents.store(correction*100.f,std::memory_order_relaxed);
        if(!active&&(!ready||fade<=0.f))clear();
    }
private:
    double wrap(double p)const{while(p<0)p+=size;while(p>=size)p-=size;return p;}
    float read(int ch,double at)const{int i=(int)at;float f=(float)(at-i);return ring[ch][i]+(ring[ch][(i+1)%size]-ring[ch][i])*f;}
    void unvoiced(){voiced=false;desired=0;heldTarget=-999;heldFrames=0;meterHz.store(0);meterNote.store(0);meterTarget.store(0);meterConfidence.store(0);}
    void detect(const Settings& s){
        // Copy oldest-to-newest once, avoiding modulo operations in lag loop.
        for(int i=0;i<Window;++i)frame[i]=ds[(dsPos+i)%Window];
        float energy=0;for(int i=Window-Compare;i<Window;++i)energy+=frame[i]*frame[i];
        if(energy/Compare<.000001f){unvoiced();return;}
        const float low[]={55,75,115},high[]={420,700,1050};
        int minLag=jlimit(2,MaxLag-2,(int)std::floor(dsRate/high[s.range]));
        int maxLag=jlimit(minLag+2,MaxLag,(int)std::ceil(dsRate/low[s.range]));
        float sum=0;diff[0]=1;
        for(int lag=1;lag<=maxLag;++lag){
            float d=0;for(int j=0;j<Compare;++j){float x=frame[Window-Compare+j]-frame[Window-Compare+j-lag];d+=x*x;}
            sum+=d;diff[lag]=sum>1e-12f?d*lag/sum:1.f;
        }
        int best=-1;float quality=1;
        for(int lag=minLag;lag<=maxLag;++lag){
            if(diff[lag]<.18f){while(lag<maxLag&&diff[lag+1]<diff[lag])++lag;best=lag;quality=diff[lag];break;}
            if(diff[lag]<quality){quality=diff[lag];best=lag;}
        }
        if(best<minLag||quality>.27f){unvoiced();return;}
        float lag=(float)best;
        if(best>minLag&&best<maxLag){float a=diff[best-1],b=diff[best],c=diff[best+1],den=a-2*b+c;if(std::abs(den)>1e-7f)lag+=jlimit(-.5f,.5f,.5f*(a-c)/den);}
        float hz=dsRate/lag,midi=69.f+12.f*std::log2(hz/jlimit(415.f,466.f,s.v[Reference]));
        if(!std::isfinite(midi)){unvoiced();return;}
        float target=nearest(midi,s);
        // Note hysteresis reduces chattering at semitone boundaries.
        if(s.v[Humanize]>0&&heldTarget>-100&&allowed((int)heldTarget,s)&&std::abs(midi-heldTarget)<=std::abs(midi-target)+s.v[Humanize]*.0025f)target=heldTarget;
        if(target==heldTarget)heldFrames=jmin(1000,heldFrames+1);else heldFrames=0;
        heldTarget=target;float delta=target-midi;
        float strength=s.v[Strength]*.01f;
        strength*=1-s.v[Humanize]*.006f*jlimit(0.f,1.f,1.f-std::abs(delta)/.35f);
        desired=jlimit(-14.f,14.f,delta*strength+s.v[Transpose]);
        ratioPeriod=(float)sr/hz;voiced=true;
        meterHz.store(hz);meterNote.store(midi);meterTarget.store(target+s.v[Transpose]);meterConfidence.store(1-quality);
    }
    std::array<std::atomic<float>,Count> params{};std::atomic<int> root{0},scale{Chromatic},range{1},custom{4095};std::atomic<bool> on{false};
    std::atomic<float> meterHz{0},meterNote{0},meterTarget{0},meterCents{0},meterConfidence{0};
    std::array<std::vector<float>,2> ring;std::array<float,Window> ds{},frame{};std::array<float,MaxLag+1> diff{};std::array<Grain,2> grains{};
    double sr=48000;float dsRate=12000,decSum=0,dc=0,fade=0,voicing=0,correction=0,desired=0,ratioPeriod=0,heldTarget=-999;
    int size=0,hop=0,base=0,decimation=4,write=0,written=0,dsPos=0,dsFilled=0,dsTick=0,decCount=0,grainTick=0,nextGrain=0,lastChannels=0,heldFrames=0;bool ready=false,voiced=false;
};
}
#endif
