// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioReverb {
enum Target { SharedOutput=0, MicSend=1, PhoneInsert=2, PeerInsert=3, MasterInsert=4, MicInsert=5 };
class Panel final:public Component, private Timer {
public:
    Panel(SonobusAudioProcessor& processor,int source,uint64_t id=0):p(processor),target(source),peerId(id){
        String peerName;available=readState(state,stateEnabled,peerName);
        title.setText(target==MicInsert?"STUDIO REVERB / MIC INSERT":target==MicSend?"STUDIO REVERB / INPUT SEND":target==SharedOutput?"STUDIO REVERB / SHARED SEND":target==PhoneInsert?"STUDIO REVERB / PHONE":target==MasterInsert?"STUDIO REVERB / MASTER":"REVERB / "+peerName,dontSendNotification);title.setFont(14.f);addAndMakeVisible(title);
        close.setButtonText("Close");close.onClick=[this]{if(auto* c=findParentComponentOfClass<CallOutBox>())c->dismiss();};addAndMakeVisible(close);
        advanced.setButtonText(target==MicSend||target==SharedOutput?"Studio engine":"Reverb enabled");advanced.setToggleState(stateEnabled,dontSendNotification);advanced.onClick=[this]{stateEnabled=advanced.getToggleState();commit();};addAndMakeVisible(advanced);
        const char* names[]={"Default","Small Room","Vocal Plate","Concert Hall","Cathedral","Ambient","Podcast Room","Bathroom","Dark Chamber","Long Space"};
        for(int i=0;i<10;++i)presets.addItem(names[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");presets.onChange=[this]{if(presets.getSelectedId()>0){state=preset(presets.getSelectedId());stateEnabled=true;advanced.setToggleState(true,dontSendNotification);sync();commit();}};addAndMakeVisible(presets);
        const char* labels[]={"Size","Decay","Pre-delay","Diffusion","Damping","Low cut","High cut","Bass decay","Crossover","Mod depth","Mod rate","Stereo width","Early","Wet"};
        const char* units[]={" %"," s"," ms"," %"," Hz"," Hz"," Hz"," x"," Hz"," ms"," Hz"," %"," %"," %"};
        const float lo[]={0,.15f,0,0,500,20,1000,.25f,60,0,.05f,0,0,0};
        const float hi[]={100,15,150,100,18000,2000,20000,3,2000,5,4,150,100,100};
        auto vals=state;
        for(int i=0;i<Count;++i){
            auto& s=knobs[i];auto& label=namesLabel[i];label.setText(labels[i],dontSendNotification);label.setFont(12.f);label.setJustificationType(Justification::centred);addAndMakeVisible(label);
            s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);s.setTextBoxStyle(Slider::TextBoxBelow,false,65,19);s.setRange(lo[i],hi[i],(i==Decay||i==Bass||i==ModDepth||i==ModRate)?.01:1);s.setTextValueSuffix(units[i]);s.setValue(vals[i],dontSendNotification);
            if(i==Decay||i==LowCut||i==HighCut||i==Damping||i==Cross)s.setSkewFactorFromMidPoint(std::sqrt(lo[i]*hi[i]));
            s.onValueChange=[this]{for(int k=0;k<Count;++k)state[k]=(float)knobs[k].getValue();presets.setSelectedId(0,dontSendNotification);commit();};addAndMakeVisible(s);
        }
        footer.setText(target==MicInsert?"Applies to microphone send and monitor.":target==MicSend?"Set Input Reverb Send in mic FX to hear the effect.":target==SharedOutput?"Uses the existing monitor reverb sends.":target==PhoneInsert?"Applies to shared audio and SonoBus phone monitor.":target==MasterInsert?"Entire local mix only. No effect on transmission.":"Local listening only. Other users are unaffected.",dontSendNotification);footer.setFont(11.f);footer.setJustificationType(Justification::centred);addAndMakeVisible(footer);
        if(!available)disablePeer();if(target==PeerInsert)startTimerHz(2);
    }
    void setRackReturn(std::function<void()> cb){close.setButtonText("Rack");close.onClick=std::move(cb);}
    void sync(){for(int i=0;i<Count;++i)knobs[i].setValue(state[i],dontSendNotification);repaint();}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto top=r.removeFromTop(30);close.setBounds(top.removeFromRight(60));title.setBounds(top);
        top=r.removeFromTop(36);advanced.setBounds(top.removeFromLeft(top.getWidth()/2).reduced(2));presets.setBounds(top.reduced(2));
        footer.setBounds(r.removeFromBottom(32));plot=r.removeFromTop(jlimit(48,100,r.getHeight()/5)).reduced(2);
        int cols=r.getWidth()>480?7:4,rows=(Count+cols-1)/cols;
        for(int i=0;i<Count;++i){int x=i%cols,y=i/cols;auto b=Rectangle<int>(r.getX()+x*r.getWidth()/cols,r.getY()+y*r.getHeight()/rows,(x+1)*r.getWidth()/cols-x*r.getWidth()/cols,(y+1)*r.getHeight()/rows-y*r.getHeight()/rows).reduced(2);namesLabel[i].setBounds(b.removeFromTop(17));knobs[i].setBounds(b);}
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto accent=StudioAppearance::accent(StudioAppearance::active());g.fillAll(pal.base.interpolatedWith(pal.panel,.35f));g.setColour(pal.base);g.fillRoundedRectangle(plot.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(plot.toFloat(),5,1);
        auto r=plot.toFloat().reduced(6);auto v=state;if(r.getWidth()<5)return;
        for(int k=1;k<5;++k){g.setColour(pal.edge.withAlpha(.25f));g.drawVerticalLine((int)(r.getX()+r.getWidth()*k/5),r.getY(),r.getBottom());}
        Path trace;trace.startNewSubPath(r.getX(),r.getBottom());
        float span=jmax(1.f,v[Decay]*1.25f+v[PreDelay]*.001f);
        for(int i=0;i<(int)r.getWidth();++i){float t=span*i/r.getWidth()-v[PreDelay]*.001f;float amp=t<0?0.f:std::exp(-6.9078f*t/v[Decay]);float y=r.getBottom()-r.getHeight()*.8f*amp*v[Wet]*.01f;trace.lineTo(r.getX()+i,y);}
        g.setColour(accent);g.strokePath(trace,PathStrokeType(1.7f));g.setFont(10.f);g.drawText("DECAY ENVELOPE  /  "+String(v[Decay],2)+" s",r.toNearestInt().removeFromTop(14),Justification::centredRight);
    }
private:
    Engine* bank(){
        switch(target){case MicSend:return &p.studioInputVerb;case MicInsert:return &p.studioMicInsertVerb;case SharedOutput:return &p.studioOutputVerb;case PhoneInsert:return &p.studioPhoneVerb;case MasterInsert:return &p.studioMasterVerb;default:return nullptr;}
    }
    bool readState(Values& v,bool& on,String& name){
        if(auto* b=bank()){v=b->get();on=b->enabled();return true;}
        return p.getStudioPeerReverb(peerId,v,on,name);
    }
    void commit(){
        if(!available)return;
        if(auto* b=bank()){b->set(state);b->enable(stateEnabled);if(target==SharedOutput&&stateEnabled)p.setMainReverbEnabled(true);}
        else if(!p.setStudioPeerReverb(peerId,state,stateEnabled))disablePeer();
        repaint();
    }
    void disablePeer(){
        available=false;advanced.setEnabled(false);presets.setEnabled(false);
        for(auto& k:knobs)k.setEnabled(false);
        footer.setText("Participant disconnected. Close to return.",dontSendNotification);
    }
    void timerCallback()override{
        Values v;bool on=false;String name;
        if(available&&!readState(v,on,name))disablePeer();
    }
    SonobusAudioProcessor& p;int target;uint64_t peerId;Values state=defaults();bool stateEnabled=false,available=true;
    Label title,footer;TextButton close;ToggleButton advanced;ComboBox presets;std::array<Slider,Count> knobs;std::array<Label,Count> namesLabel;Rectangle<int> plot;
};
inline void launch(Component& anchor,SonobusAudioProcessor& processor,int target,uint64_t peerId=0){
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);auto* p=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,p,target,peerId]{if(!safe||Component::getCurrentlyModalComponent()!=nullptr)return;auto panel=std::make_unique<Panel>(*p,target,peerId);panel->setSize(jmax(180,safe->getWidth()-22),jmin(560,jmax(220,safe->getHeight()-44)));auto& box=CallOutBox::launchAsynchronously(std::move(panel),safe->getLocalBounds().withSizeKeepingCentre(2,2),safe.getComponent(),false);box.setDismissalMouseClicksAreAlwaysConsumed(true);});
}
}
#endif
