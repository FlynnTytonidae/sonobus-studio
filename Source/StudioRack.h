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
