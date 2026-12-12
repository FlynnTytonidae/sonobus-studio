// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "JuceHeader.h"
#if JUCE_ANDROID
#include <array>
#include <atomic>
#include <complex>
#include <cmath>
#include <cstdint>
namespace StudioEQ {
using namespace juce;
enum Type { Off=0, Bell, LowShelf, HighShelf, HighPass, LowPass, Notch };
struct Band { int type=Off; float hz=1000,db=0,q=.707f; };
using Settings=std::array<Band,7>;
inline Settings flat(){return {{{LowShelf,65,0,.707f},{Bell,160,0,.9f},{Bell,400,0,1.f},{Bell,1000,0,1.f},{Bell,2500,0,1.f},{Bell,6000,0,.9f},{HighShelf,12000,0,.707f}}};}
inline Settings preset(int id){
    auto a=flat();
    if(id==2){a[0]={HighPass,300,0,.707f};a[3]={Bell,1500,3,1};a[6]={LowPass,3400,0,.707f};}
    if(id==3)a[0]={HighPass,80,0,.707f};
    if(id==4){a[0]={HighPass,80,0,.707f};a[2].db=-3;a[4].db=3;a[6].db=1.5f;}
    if(id==5){a[0].db=1.5f;a[2].db=-1.5f;a[6].db=1.5f;}
    if(id==6){a[0].db=5;a[1].db=2;a[6].db=-1;}
    if(id==7){a[0]={HighPass,110,0,.707f};a[1].db=-3;a[2].db=-2;a[4].db=3;}
    if(id==8){a[0]={HighPass,65,0,.707f};a[5]={Bell,6500,-5,3};}
    if(id==9){a[0]={HighPass,500,0,.707f};a[3]={Bell,1800,5,1.4f};a[6]={LowPass,2800,0,.707f};}
    if(id==10){a[0]={Notch,60,0,12};a[1]={Notch,120,0,12};}
    if(id==11){a[0]={Notch,50,0,12};a[1]={Notch,100,0,12};}
    return a;
}
struct Coeff {double b0=1,b1=0,b2=0,a1=0,a2=0;};
inline Coeff coefficients(Band x,double rate){
    if(x.type==Off||rate<100)return {};
    double f=jlimit(10.0,rate*.475,(double)x.hz),q=jlimit(.2,12.,(double)x.q);
    double w=2*MathConstants<double>::pi*f/rate,s=std::sin(w),c=std::cos(w),A=std::pow(10.,x.db/40.),alpha=s/(2*q);
    double b0=1,b1=0,b2=0,a0=1,a1=0,a2=0;
    switch(x.type){
    case Bell:b0=1+alpha*A;b1=-2*c;b2=1-alpha*A;a0=1+alpha/A;a1=-2*c;a2=1-alpha/A;break;
    case HighPass:b0=(1+c)/2;b1=-(1+c);b2=b0;a0=1+alpha;a1=-2*c;a2=1-alpha;break;
    case LowPass:b0=(1-c)/2;b1=1-c;b2=b0;a0=1+alpha;a1=-2*c;a2=1-alpha;break;
    case Notch:b0=1;b1=-2*c;b2=1;a0=1+alpha;a1=-2*c;a2=1-alpha;break;
    case LowShelf: {double k=2*std::sqrt(A)*s/std::sqrt(2.0);b0=A*((A+1)-(A-1)*c+k);b1=2*A*((A-1)-(A+1)*c);b2=A*((A+1)-(A-1)*c-k);a0=(A+1)+(A-1)*c+k;a1=-2*((A-1)+(A+1)*c);a2=(A+1)+(A-1)*c-k;break;}
    case HighShelf:{double k=2*std::sqrt(A)*s/std::sqrt(2.0);b0=A*((A+1)+(A-1)*c+k);b1=-2*A*((A-1)+(A+1)*c);b2=A*((A+1)+(A-1)*c-k);a0=(A+1)-(A-1)*c+k;a1=2*((A-1)-(A+1)*c);a2=(A+1)-(A-1)*c-k;break;}
    default:return {};
    }return {b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
}
inline double response(Coeff c,double f,double rate){
    auto z=std::polar(1.0,-2*MathConstants<double>::pi*f/rate);
    return 20*std::log10(jmax(1e-9,std::abs((c.b0+c.b1*z+c.b2*z*z)/(1.0+c.a1*z+c.a2*z*z))));
}
// Atomic per-band settings; the audio thread owns all filter states.
class Bank {
    static constexpr int channelsMax=64;
    struct State {double z1=0,z2=0;};
    struct Engine {
        std::array<Coeff,7> coeff{};
        std::array<std::array<State,7>,channelsMax> state{};
        double run(double x,int ch){
            for(int k=0;k<7;++k){auto& s=state[ch][k];auto& c=coeff[k];
                double y=c.b0*x+s.z1;s.z1=c.b1*x-c.a1*y+s.z2;s.z2=c.b2*x-c.a2*y;x=y;}
            return x;
        }
    };
    static uint64_t encode(Band x){
        return uint64_t(jlimit(0,6,x.type)) | (uint64_t(jlimit(20,20000,(int)std::lround(x.hz)))<<3)
            | (uint64_t(jlimit(0,4800,(int)std::lround((x.db+24)*100)))<<18)
            | (uint64_t(jlimit(20,1200,(int)std::lround(x.q*100)))<<31);
    }
    static Band decode(uint64_t n){return {(int)(n&7),float((n>>3)&32767),float((n>>18)&8191)/100-24,float((n>>31)&2047)/100};}
public:
    Bank(){set(flat(),false);}
    void set(Settings a,bool enabled){
        for(int i=0;i<7;++i)params[i].store(encode(a[i]),std::memory_order_relaxed);
        on.store(enabled,std::memory_order_release);
        revision.fetch_add(1,std::memory_order_release);
    }
    Settings get()const{Settings a;for(int i=0;i<7;++i)a[i]=decode(params[i].load());return a;}
    bool enabled()const{return on.load();}
    void reset(){current=Engine{};previous=Engine{};seen=0;rate=0;running=false;}
    void process(AudioBuffer<float>& b,int n,int channels,double sr){
        auto rev=revision.load(std::memory_order_acquire);bool enable=on.load(std::memory_order_acquire);
        if(!enable&&!running)return;
        if(sr<100||n<=0)return;
        bool change=rev!=seen||rate!=sr||enable!=running;
        if(change){
            if(rate!=sr){current=Engine{};running=false;}
            previous=current;current=Engine{};
            if(enable){auto a=get();for(int k=0;k<7;++k)current.coeff[k]=coefficients(a[k],sr);}
            seen=rev;rate=sr;
        }
        bool oldOn=running;running=enable;
        n=jmin(n,b.getNumSamples());channels=jmin(channels,b.getNumChannels(),channelsMax);
        for(int ch=0;ch<channels;++ch){auto* x=b.getWritePointer(ch);
            for(int i=0;i<n;++i){
                double dry=x[i],y=enable?current.run(dry,ch):dry;
                if(change){double old=oldOn?previous.run(dry,ch):dry;double t=double(i+1)/n;y=old+(y-old)*t;}
                x[i]=std::isfinite(y)?float(y):0.f;
            }
        }
    }
    bool needsProcess()const{return enabled()||running;}
private:
    std::array<std::atomic<uint64_t>,7> params{};
    std::atomic<bool> on{false};std::atomic<unsigned> revision{1};
    unsigned seen=0;double rate=0;bool running=false;
    Engine current,previous;
};
}
#endif
