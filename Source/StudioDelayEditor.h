// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioDelay {
class Panel final:public Component, private Timer {
public:
    Panel(SonobusAudioProcessor& proc,int source,uint64_t id=0):p(proc),target(source),peerId(id){
        String name;available=read(state,stateEnabled,bpm,name);
        title.setText(source==1?"STUDIO DELAY / MIC":source==2?"STUDIO DELAY / PHONE":source==4?"DELAY / "+name:"STUDIO DELAY / MASTER",dontSendNotification);
        title.setFont(14.f);addAndMakeVisible(title);
        close.setButtonText("Close");close.onClick=[this]{if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();};addAndMakeVisible(close);
        enabled.setButtonText("Delay enabled");enabled.setToggleState(stateEnabled,dontSendNotification);enabled.onClick=[this]{stateEnabled=enabled.getToggleState();write();repaint();};addAndMakeVisible(enabled);
        const char* ps[]={"Default","Slapback","Ping-Pong 1/8","Tape Echo","Dotted Eighth","Stereo Doubler","Ambient Trails","Lo-fi Echo","Quarter Ping-Pong","Vocal Throw"};
        for(int i=0;i<10;++i)presets.addItem(ps[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");presets.onChange=[this]{int id=presets.getSelectedId();if(id){state=preset(id);stateEnabled=true;enabled.setToggleState(true,dontSendNotification);load();write();}};addAndMakeVisible(presets);
        mode.addItem("Stereo",1);mode.addItem("Ping-pong",2);mode.addItem("Cross feedback",3);mode.onChange=[this]{commit();};addAndMakeVisible(mode);
        sync.setButtonText("Tempo sync");sync.onClick=[this]{commit();};addAndMakeVisible(sync);
        const char* divisions[]={"1/32","1/16","1/8 triplet","1/8","1/8 dotted","1/4","1/4 dotted","1/2","1/2 dotted","1 bar"};
        for(int i=0;i<10;++i)division.addItem(divisions[i],i+1);
        division.onChange=[this]{commit();};addAndMakeVisible(division);
        const char* ns[]={"Time","Feedback","Mix","L/R offset","Low cut","High cut","Mod depth","Mod rate","Drive"};
        const char* units[]={" ms"," %"," %"," %"," Hz"," Hz"," ms"," Hz"," %"};
        const float lo[]={1,0,0,-25,20,500,0,.05f,0};
        const float hi[]={4000,92,100,25,2000,20000,8,5,100};
        for(int i=0;i<Count;++i){
            labels[i].setText(ns[i],dontSendNotification);labels[i].setFont(12.f);labels[i].setJustificationType(Justification::centred);addAndMakeVisible(labels[i]);
            auto& k=knobs[i];k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);k.setTextBoxStyle(Slider::TextBoxBelow,false,68,19);k.setRange(lo[i],hi[i],i==ModRate||i==ModDepth?.01:1);
            k.setTextValueSuffix(units[i]);if(i==TimeMs||i==LowCut||i==HighCut||i==ModRate)k.setSkewFactorFromMidPoint(std::sqrt(lo[i]*hi[i]));
            k.onValueChange=[this]{commit();};addAndMakeVisible(k);
        }
        footer.setFont(11.f);footer.setJustificationType(Justification::centred);addAndMakeVisible(footer);
        load();if(!available)disablePeer();startTimerHz(5);
    }
    void setRackReturn(std::function<void()> cb){close.setButtonText("Rack");close.onClick=std::move(cb);}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto row=r.removeFromTop(32);close.setBounds(row.removeFromRight(62).reduced(1));title.setBounds(row);
        row=r.removeFromTop(35);enabled.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));presets.setBounds(row.reduced(2));
        row=r.removeFromTop(34);mode.setBounds(row.removeFromLeft(row.getWidth()*2/5).reduced(2));sync.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(1));division.setBounds(row.reduced(1));
        footer.setBounds(r.removeFromBottom(24));plot=r.removeFromTop(jlimit(45,105,r.getHeight()/4)).reduced(2);
        int cols=r.getWidth()>480?5:3,rows=(Count+cols-1)/cols;
        for(int i=0;i<Count;++i){int x=i%cols,y=i/cols;Rectangle<int> b(r.getX()+x*r.getWidth()/cols,r.getY()+y*r.getHeight()/rows,(x+1)*r.getWidth()/cols-x*r.getWidth()/cols,(y+1)*r.getHeight()/rows-y*r.getHeight()/rows);b=b.reduced(2);labels[i].setBounds(b.removeFromTop(17));knobs[i].setBounds(b);}
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto accent=StudioAppearance::accent(StudioAppearance::active());
        g.fillAll(pal.base.interpolatedWith(pal.panel,.35f));g.setColour(pal.base);g.fillRoundedRectangle(plot.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(plot.toFloat(),5,1);
        auto r=plot.toFloat().reduced(7);if(r.getWidth()<10||r.getHeight()<20)return;
        auto s=state;float delay=delayMs(s),fb=jlimit(0.f,.92f,s.v[Feedback]*.01f),mix=s.v[Mix]*.01f;
        auto head=r.removeFromTop(14);g.setColour(accent);g.setFont(10.f);g.drawText(String(delay,0)+" ms  /  ECHO ENVELOPE",head.toNearestInt(),Justification::centredRight);
        r.removeFromBottom(12);float span=delay*8;
        for(int i=0;i<=8;++i){float x=r.getX()+r.getWidth()*i/8.f;g.setColour(pal.edge.withAlpha(.3f));g.drawVerticalLine((int)x,r.getY(),r.getBottom());}
        g.setColour(accent.withAlpha(.65f));g.drawVerticalLine((int)r.getX(),r.getBottom()-(1-mix)*r.getHeight(),r.getBottom());
        for(int i=1;i<=8;++i){float x=r.getX()+r.getWidth()*i/8.f-1;float a=mix*std::pow(fb,i-1);g.setColour(accent.withAlpha(s.mode==PingPong&&i%2?.5f:.95f));g.drawLine(x,r.getBottom(),x,r.getBottom()-a*r.getHeight(),2.f);}
        g.setColour(pal.edge);g.drawHorizontalLine((int)r.getBottom(),r.getX(),r.getRight());g.setFont(10.f);g.drawText("0",Rectangle<int>((int)r.getX(),(int)r.getBottom(),20,12),Justification::left);g.drawText(String(span/1000,2)+" s",Rectangle<int>((int)r.getRight()-60,(int)r.getBottom(),60,12),Justification::right);
    }
private:
    Engine* bank(){switch(target){case 1:return &p.studioMicDelay;case 2:return &p.studioPhoneDelay;case 3:return &p.studioReceiveDelay;default:return nullptr;}}
    bool read(Settings& s,bool& on,float& tempo,String& name){if(auto* b=bank()){s=b->get();on=b->enabled();tempo=b->tempo();return true;}return p.getStudioPeerDelay(peerId,s,on,tempo,name);}
    void write(){if(!available)return;if(auto* b=bank()){b->set(state);b->enable(stateEnabled);}else if(!p.setStudioPeerDelay(peerId,state,stateEnabled))disablePeer();}
    float delayMs(const Settings& s)const{return jlimit(1.f,4000.f,s.sync?60000.f/jlimit(30.f,300.f,bpm)*beats(s.division):s.v[TimeMs]);}
    void load(){auto s=state;for(int i=0;i<Count;++i)knobs[i].setValue(s.v[i],dontSendNotification);mode.setSelectedId(s.mode+1,dontSendNotification);division.setSelectedId(s.division+1,dontSendNotification);sync.setToggleState(s.sync,dontSendNotification);updateState();}
    void commit(){for(int i=0;i<Count;++i)state.v[i]=(float)knobs[i].getValue();state.mode=mode.getSelectedId()-1;state.division=division.getSelectedId()-1;state.sync=sync.getToggleState();write();presets.setSelectedId(0,dontSendNotification);updateState();}
    void updateState(){bool on=sync.getToggleState();knobs[TimeMs].setEnabled(available&&!on);division.setEnabled(available&&on);timerCallback();}
    void disablePeer(){available=false;enabled.setEnabled(false);presets.setEnabled(false);mode.setEnabled(false);sync.setEnabled(false);division.setEnabled(false);for(auto& k:knobs)k.setEnabled(false);footer.setText("Participant disconnected.",dontSendNotification);}
    void timerCallback()override{if(!available)return;Settings s;bool on=false;String name;if(!read(s,on,bpm,name)){disablePeer();return;}footer.setText(state.sync?"Metronome: "+String(bpm,1)+" BPM   /   "+String(delayMs(state),0)+" ms":"Free time   /   "+String(delayMs(state),0)+" ms",dontSendNotification);repaint();}
    SonobusAudioProcessor& p;int target;uint64_t peerId;Settings state;bool stateEnabled=false,available=true;float bpm=100;
    Label title,footer;TextButton close;ToggleButton enabled,sync;ComboBox presets,mode,division;std::array<Slider,Count> knobs;std::array<Label,Count> labels;Rectangle<int> plot;
};
inline void launch(Component& anchor,SonobusAudioProcessor& processor,int source){
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);auto* p=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,p,source]{if(!safe||Component::getCurrentlyModalComponent()!=nullptr)return;auto panel=std::make_unique<Panel>(*p,source);panel->setSize(jmax(180,safe->getWidth()-22),jmin(540,jmax(220,safe->getHeight()-44)));auto& box=CallOutBox::launchAsynchronously(std::move(panel),safe->getLocalBounds().withSizeKeepingCentre(2,2),safe.getComponent(),false);box.setDismissalMouseClicksAreAlwaysConsumed(true);});
}
}
#endif
