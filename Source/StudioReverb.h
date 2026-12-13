// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
namespace StudioReverb {
using namespace juce;
// Wet-only stereo feedback delay network. Existing SonoBus sends and dry path
// are retained. Parameter snapshots use atomics; delay storage allocated in prepare.
enum Param { Size,Decay,PreDelay,Diffusion,Damping,LowCut,HighCut,Bass,Cross,ModDepth,ModRate,Width,Early,Wet,Count };
using Values=std::array<float,Count>;
inline Values defaults(){return {{65,1.8f,22,80,6200,120,12500,1.0f,300,1.2f,.6f,100,25,28}};}
inline Values preset(int n){
    auto v=defaults();
    switch(n){
    case 2:v={{24,.55f,7,85,7000,100,15000,1,300,.3f,.7f,90,45,22}};break;
    case 3:v={{42,1.2f,16,90,7200,150,14000,.9f,300,1.4f,.8f,110,22,30}};break;
    case 4:v={{75,2.8f,35,95,5400,150,11500,1.2f,250,1.7f,.5f,120,20,35}};break;
    case 5:v={{100,6.5f,52,98,3800,90,9500,1.3f,220,2.2f,.3f,130,17,42}};break;
    case 6:v={{88,4.5f,60,82,7800,180,15000,.8f,350,3.5f,.35f,140,15,40}};break;
    case 7:v={{30,.35f,0,65,5500,200,9000,.8f,400,0,.5f,60,55,14}};break;
    case 8:v={{12,.22f,1,35,3200,300,6500,.7f,450,0,.5f,50,70,45}};break;
    case 9:v={{60,3.8f,24,90,2200,75,6000,1.8f,200,.8f,.4f,110,22,35}};break;
    case 10:v={{96,12.f,80,98,9000,200,16000,1,300,4,.25f,150,10,48}};break;
    }return v;
}
class Engine {
    struct Line {std::vector<float> mem;int pos=0,filled=0;float damp=0,low=0;};
public:
    Engine(){set(defaults());}
    void set(const Values& v){for(int i=0;i<Count;++i)params[i].store(v[i],std::memory_order_relaxed);}
    Values get()const{Values v{};for(int i=0;i<Count;++i)v[i]=params[i].load(std::memory_order_relaxed);return v;}
    void enable(bool b){on.store(b);}
    bool enabled()const{return on.load();}
    void prepare(double sampleRate){
        sr=jlimit(8000.,192000.,sampleRate);
        int n=(int)(sr*.32)+8;
        for(auto& l:lines){l.mem.assign(n,0.f);l.pos=l.filled=0;l.damp=l.low=0;}
        for(auto& l:pre){l.mem.assign(n,0.f);l.pos=l.filled=0;l.damp=l.low=0;}
        smooth=get();phase=0;hp.fill(0);lp.fill(0);insertFade=0;
    }
    // Reset history in constant time; old ring data is inaccessible until overwritten.
    void reset(){
        for(auto& l:lines){l.pos=l.filled=0;l.damp=l.low=0;}
        for(auto& l:pre){l.pos=l.filled=0;l.damp=l.low=0;}
        hp.fill(0);lp.fill(0);phase=0;smooth=get();insertFade=0;
    }
    bool needsInsert()const{return enabled()||insertFade>0.f;}
    void clearInsert(){if(insertFade>0.f)reset();}
    void process(AudioBuffer<float>& buffer,int n){render(buffer,n,buffer.getNumChannels(),false);}
    void processInsert(AudioBuffer<float>& buffer,int n,int channels){
        if(!needsInsert())return;
        render(buffer,n,channels,true);
    }
private:
    void render(AudioBuffer<float>& buffer,int n,int channels,bool insert){
        channels=jmin(channels,buffer.getNumChannels());
        if(lines[0].mem.empty()||channels<1||n<=0)return;
        n=jmin(n,buffer.getNumSamples());auto target=get();
        auto* l=buffer.getWritePointer(0);auto* r=channels>1?buffer.getWritePointer(1):nullptr;
        const bool active=!insert||enabled();
        const float fadeStep=1.f/((float)sr*.025f);
        const float s=(float)sr,pi=MathConstants<float>::pi;
        auto coeff=[&](float hz){return 1-std::exp(-2*pi*jlimit(10.f,s*.45f,hz)/s);};
        const float hpc=coeff(target[LowCut]),lpc=coeff(target[HighCut]),dampc=coeff(target[Damping]),crossc=coeff(target[Cross]);
        const float delayMs[]={29.7f,37.1f,41.1f,43.7f,53.1f,59.3f,67.7f,71.9f};
        float delays[8],gains[8],bassGains[8],mods[8],modSteps[8];
        const float room=.25f+1.65f*target[Size]/100.f;
        const float decay=jmax(.15f,target[Decay]),bass=jmax(.25f,target[Bass]);
        const float phaseEnd=phase+2*pi*target[ModRate]*n/s;
        for(int k=0;k<8;++k){delays[k]=delayMs[k]*room*s*.001f;gains[k]=std::pow(.001f,delayMs[k]*room*.001f/decay);bassGains[k]=std::pow(.001f,delayMs[k]*room*.001f/(decay*bass));mods[k]=std::sin(phase+k*.785398f)*smooth[ModDepth]*s*.001f;float end=std::sin(phaseEnd+k*.785398f)*target[ModDepth]*s*.001f;modSteps[k]=(end-mods[k])/n;}
        const float mix=jlimit(0.f,1.f,target[Diffusion]*.01f);
        float width=smooth[Width]*.01f,er=smooth[Early]*.01f,wet=smooth[Wet]*.01f;
        const float widthStep=(target[Width]*.01f-width)/n,erStep=(target[Early]*.01f-er)/n,wetStep=(target[Wet]*.01f-wet)/n;
        float predelay=smooth[PreDelay],predelayStep=(target[PreDelay]-predelay)/n;
        const float oldRoom=.25f+1.65f*smooth[Size]/100.f,roomStep=(room-oldRoom)/n;float currentRoom=oldRoom;
        for(int i=0;i<n;++i){
            width+=widthStep;er+=erStep;wet+=wetStep;predelay+=predelayStep;currentRoom+=roomStep;
            float in[2]={l[i],r?r[i]:l[i]},d[2],early[2];
            for(int ch=0;ch<2;++ch){
                hp[ch]+=hpc*(in[ch]-hp[ch]);float x=in[ch]-hp[ch];lp[ch]+=lpc*(x-lp[ch]);put(pre[ch],lp[ch]);
                d[ch]=read(pre[ch],jmax(1.f,predelay*s*.001f+1));
                early[ch]=.55f*read(pre[ch],(predelay+7.f*currentRoom)*s*.001f+1)+.3f*read(pre[1-ch],(predelay+13.f*currentRoom)*s*.001f+1)+.15f*read(pre[ch],(predelay+23.f*currentRoom)*s*.001f+1);
            }
            float y[8],fb[8],sum=0;
            for(int k=0;k<8;++k){auto& line=lines[k];y[k]=read(line,delays[k]*currentRoom/room+mods[k]);mods[k]+=modSteps[k];line.damp+=dampc*(y[k]-line.damp);line.low+=crossc*(line.damp-line.low);fb[k]=gains[k]*(line.damp-line.low)+bassGains[k]*line.low;sum+=fb[k];}
            for(int k=0;k<8;++k){float mixed=fb[k]-.25f*sum;float x=(1-mix)*fb[k]+mix*mixed;float injected=(k%2?d[1]:d[0])*(k%4<2?1.f:-1.f)*.25f;put(lines[k],jlimit(-8.f,8.f,x+injected));}
            float a=(y[0]-y[2]+y[4]-y[6])*.5f,b=(y[1]-y[3]+y[5]-y[7])*.5f;
            a=a*wet+early[0]*er;b=b*wet+early[1]*er;
            float mid=(a+b)*.5f,side=(a-b)*.5f*width;
            if(insert){
                insertFade=jlimit(0.f,1.f,insertFade+(active?fadeStep:-fadeStep));
                // Dry remains unity. Early and Wet are independent effect return levels.
                l[i]=in[0]+insertFade*(r?mid+side:mid);
                if(r)r[i]=in[1]+insertFade*(mid-side);
            }else{
                l[i]=jlimit(-4.f,4.f,mid+side);if(r)r[i]=jlimit(-4.f,4.f,mid-side);
            }
        }
        phase=std::fmod(phaseEnd,2*pi);smooth=target;
        if(insert&&!active&&insertFade<=0.f)reset();
    }
private:
    static float read(const Line& l,float delay){int n=(int)l.mem.size();float d=jlimit(1.f,float(n-2),delay);if(std::ceil(d)>l.filled)return 0.f;float pos=l.pos-d;while(pos<0)pos+=n;int i=(int)pos;float fraction=pos-i;return fraction==0.f?l.mem[i]:l.mem[i]+(l.mem[(i+1)%n]-l.mem[i])*fraction;}
    static void put(Line& l,float x){l.mem[l.pos]=std::isfinite(x)?x:0;if(++l.pos==(int)l.mem.size())l.pos=0;l.filled=jmin((int)l.mem.size(),l.filled+1);}
    std::array<std::atomic<float>,Count> params{};std::atomic<bool> on{false};
    std::array<Line,8> lines;std::array<Line,2> pre;std::array<float,2> hp{},lp{};Values smooth{};double sr=48000;float phase=0,insertFade=0;
};
}
#endif
