// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioParametricEQ.h"
#include "StudioModulation.h"
#include "StudioDelay.h"
#include "StudioReverb.h"
#if JUCE_ANDROID
namespace StudioRack {
using namespace juce;
enum Effect { EQ=0, Modulation, Delay, Reverb, Count };
enum Target { Mic=1, Phone=2, Peer=3, Master=4 };
using Sequence=std::array<int,Count>;
inline Sequence defaultOrder(int target){return target==Master?Sequence{{EQ,Delay,Modulation,Reverb}}:Sequence{{EQ,Modulation,Delay,Reverb}};}
class Order {
public:
    explicit Order(int target=Mic):packed(pack(defaultOrder(target))){}
    Sequence get()const{auto v=packed.load(std::memory_order_acquire);Sequence s{};for(int i=0;i<Count;++i)s[i]=(v>>(2*i))&3;return s;}
    bool set(const Sequence& s){unsigned used=0;for(int k:s){if(k<0||k>=Count||(used&(1u<<k)))return false;used|=1u<<k;}packed.store(pack(s),std::memory_order_release);return true;}
private:
    static unsigned pack(const Sequence& s){unsigned v=0;for(int i=0;i<Count;++i)v|=(unsigned)s[i]<<(2*i);return v;}
    std::atomic<unsigned> packed;
};
struct Snapshot {Sequence order=defaultOrder(Mic);std::array<bool,Count> enabled{};int modMode=0;String name;};
inline void read(Snapshot& s,const Order& o,StudioEQ::Bank& eq,StudioModulation::Engine& mod,StudioDelay::Engine& delay,StudioReverb::Engine& verb){
    s.order=o.get();s.enabled={{eq.enabled(),mod.enabled(),delay.enabled(),verb.enabled()}};s.modMode=mod.get().mode;
}
inline bool setEnabled(int effect,bool on,StudioEQ::Bank& eq,StudioModulation::Engine& mod,StudioDelay::Engine& delay,StudioReverb::Engine& verb){
    switch(effect){case EQ:eq.set(eq.get(),on);break;case Modulation:mod.enable(on);break;case Delay:delay.enable(on);break;case Reverb:verb.enable(on);break;default:return false;}return true;
}
struct Chain {
    Sequence order=defaultOrder(Mic);std::array<bool,Count> enabled{};
    StudioEQ::Settings eq=StudioEQ::flat();StudioModulation::Settings mod;StudioDelay::Settings delay;StudioReverb::Values verb=StudioReverb::defaults();
};
inline void capture(Chain& c,const Order& o,StudioEQ::Bank& eq,StudioModulation::Engine& mod,StudioDelay::Engine& delay,StudioReverb::Engine& verb){
    c.order=o.get();c.enabled={{eq.enabled(),mod.enabled(),delay.enabled(),verb.enabled()}};
    c.eq=eq.get();c.mod=mod.get();c.delay=delay.get();c.verb=verb.get();
}
inline bool apply(const Chain& c,Order& o,StudioEQ::Bank& eq,StudioModulation::Engine& mod,StudioDelay::Engine& delay,StudioReverb::Engine& verb){
    if(!o.set(c.order))return false;
    eq.set(c.eq,c.enabled[EQ]);mod.set(c.mod);mod.enable(c.enabled[Modulation]);delay.set(c.delay);delay.enable(c.enabled[Delay]);verb.set(c.verb);verb.enable(c.enabled[Reverb]);return true;
}
inline File presetDirectory(){return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("SonoBus Studio FX Chains");}
inline bool save(const Chain& c,const File& file){
    XmlElement root("STUDIO_FX_CHAIN");root.setAttribute("version",1);
    for(int i=0;i<Count;++i){root.setAttribute("slot"+String(i),c.order[i]);root.setAttribute("enabled"+String(i),(int)c.enabled[i]);}
    for(int i=0;i<7;++i){auto b=c.eq[i];auto prefix="eq"+String(i);root.setAttribute(prefix+"type",b.type);root.setAttribute(prefix+"hz",double(b.hz));root.setAttribute(prefix+"db",double(b.db));root.setAttribute(prefix+"q",double(b.q));}
    for(int i=0;i<StudioModulation::Count;++i)root.setAttribute("mod"+String(i),double(c.mod.v[i]));
    for(int i=0;i<StudioDelay::Count;++i)root.setAttribute("delay"+String(i),double(c.delay.v[i]));
    for(int i=0;i<StudioReverb::Count;++i)root.setAttribute("verb"+String(i),double(c.verb[i]));
    root.setAttribute("modMode",c.mod.mode);root.setAttribute("modStages",c.mod.stages);root.setAttribute("delayMode",c.delay.mode);root.setAttribute("delayDivision",c.delay.division);root.setAttribute("delaySync",(int)c.delay.sync);
    return root.writeTo(file);
}
inline bool load(Chain& c,const File& file){
    auto root=XmlDocument::parse(file);if(!root||!root->hasTagName("STUDIO_FX_CHAIN")||root->getIntAttribute("version")!=1)return false;
    Chain v;unsigned used=0;
    for(int i=0;i<Count;++i){int k=root->getIntAttribute("slot"+String(i),-1);if(k<0||k>=Count||(used&(1u<<k)))return false;used|=1u<<k;v.order[i]=k;v.enabled[i]=root->getBoolAttribute("enabled"+String(i),false);}
    auto f=[&](const String& key,float fallback,float lo,float hi){double value=root->getDoubleAttribute(key,fallback);return std::isfinite(value)?jlimit(lo,hi,(float)value):fallback;};
    for(int i=0;i<7;++i){auto& b=v.eq[i];auto key="eq"+String(i);b.type=jlimit(0,6,root->getIntAttribute(key+"type",b.type));b.hz=f(key+"hz",b.hz,20,20000);b.db=f(key+"db",b.db,-24,24);b.q=f(key+"q",b.q,.2f,12);}
    const float ml[]={.03f,0,.5f,-80,0,0,100},mh[]={8,100,40,80,100,180,4000};
    const float dl[]={1,0,0,-25,20,500,0,.05f,0},dh[]={4000,92,100,25,2000,20000,8,5,100};
    const float rl[]={0,.15f,0,0,500,20,1000,.25f,60,0,.05f,0,0,0},rh[]={100,15,150,100,18000,2000,20000,3,2000,5,4,150,100,100};
    for(int i=0;i<StudioModulation::Count;++i)v.mod.v[i]=f("mod"+String(i),v.mod.v[i],ml[i],mh[i]);
    for(int i=0;i<StudioDelay::Count;++i)v.delay.v[i]=f("delay"+String(i),v.delay.v[i],dl[i],dh[i]);
    for(int i=0;i<StudioReverb::Count;++i)v.verb[i]=f("verb"+String(i),v.verb[i],rl[i],rh[i]);
    v.mod.mode=jlimit(0,2,root->getIntAttribute("modMode"));v.mod.stages=jlimit(2,8,root->getIntAttribute("modStages",4)/2*2);
    v.delay.mode=jlimit(0,2,root->getIntAttribute("delayMode"));v.delay.division=jlimit(0,9,root->getIntAttribute("delayDivision",4));v.delay.sync=root->getBoolAttribute("delaySync");
    c=v;return true;
}
// One atomic permutation snapshot per block; all processors operate on the same
// buffer in exactly the displayed order. Reordering preserves processor state.
template<class Tap>
inline void process(const Order& order,StudioEQ::Bank& eq,StudioModulation::Engine& mod,StudioDelay::Engine& delay,StudioReverb::Engine& verb,AudioBuffer<float>& b,int n,int ch,double rate,double bpm,Tap&& afterEQ,bool allowTime=true){
    for(int id:order.get()){
        switch(id){
            case EQ:eq.process(b,n,ch,rate);afterEQ();break;
            case Modulation:if(allowTime)mod.process(b,n,ch);else mod.clear();break;
            case Delay:if(allowTime)delay.process(b,n,ch,bpm);else delay.clear();break;
            case Reverb:if(allowTime)verb.processInsert(b,n,ch);else verb.clearInsert();break;
        }
    }
}
}
#endif
