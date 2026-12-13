// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioModulation {
enum Target { Mic=1,Phone=2,Peer=3,Master=4 };
class Panel final:public Component, private Timer {
public:
    Panel(SonobusAudioProcessor& processor,int source,uint64_t id):p(processor),target(source),peerId(id){
        String name;available=readState(state,stateEnabled,name);
        title.setText(target==Mic?"MODULATION / MIC":target==Phone?"MODULATION / PHONE":target==Master?"MODULATION / MASTER":"MODULATION / "+name,dontSendNotification);title.setFont(14.f);addAndMakeVisible(title);
        close.setButtonText("Close");close.onClick=[this]{if(auto* c=findParentComponentOfClass<CallOutBox>())c->dismiss();};addAndMakeVisible(close);
        enabled.setButtonText("Enabled");enabled.onClick=[this]{stateEnabled=enabled.getToggleState();commit();};addAndMakeVisible(enabled);
        const char* ps[]={"Default Chorus","Wide Chorus","Vocal Doubler","Classic Flange","Inverted Flange","Vintage Phaser","Deep Phaser","Shimmer Chorus","Slow Jet","Stereo Phaser"};
        for(int i=0;i<10;++i)presets.addItem(ps[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");presets.onChange=[this]{if(auto id=presets.getSelectedId()){state=preset(id);stateEnabled=true;sync();commit();}};addAndMakeVisible(presets);
        mode.addItem("Chorus",1);mode.addItem("Flanger",2);mode.addItem("Phaser",3);mode.onChange=[this]{state.mode=mode.getSelectedId()-1;if(state.mode==Flanger)state.v[Delay]=jlimit(.5f,8.f,state.v[Delay]);else if(state.mode==Chorus)state.v[Delay]=jlimit(8.f,40.f,state.v[Delay]);sync();edited();};addAndMakeVisible(mode);
        for(int i=1;i<=4;++i)stages.addItem(String(i*2)+" stages",i);
        stages.onChange=[this]{state.stages=stages.getSelectedId()*2;edited();};addAndMakeVisible(stages);
        const char* labels[]={"Rate","Depth","Base delay","Feedback","Mix","Stereo phase","Center freq"};
        const char* units[]={" Hz"," %"," ms"," %"," %"," deg"," Hz"};
        const float lo[]={.03f,0,.5f,-80,0,0,100},hi[]={8,100,40,80,100,180,4000};
        for(int i=0;i<Count;++i){
            auto& k=knobs[i];names[i].setText(labels[i],dontSendNotification);names[i].setFont(12.f);names[i].setJustificationType(Justification::centred);addAndMakeVisible(names[i]);
            k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);k.setTextBoxStyle(Slider::TextBoxBelow,false,68,19);k.setRange(lo[i],hi[i],i==Rate||i==Delay?.01:1);
            k.setTextValueSuffix(units[i]);if(i==Rate||i==Center)k.setSkewFactorFromMidPoint(std::sqrt(lo[i]*hi[i]));
            k.onValueChange=[this,i]{state.v[i]=(float)knobs[i].getValue();edited();};addAndMakeVisible(k);
        }
        footer.setFont(11.f);footer.setJustificationType(Justification::centred);footer.setText(target==Mic||target==Phone?"Send and local monitor share this effect.":"Local listening only.",dontSendNotification);addAndMakeVisible(footer);
        sync();if(!available)disablePeer();if(target==Peer)startTimerHz(2);
    }
    void setRackReturn(std::function<void()> cb){close.setButtonText("Rack");close.onClick=std::move(cb);}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto row=r.removeFromTop(32);close.setBounds(row.removeFromRight(62).reduced(1));title.setBounds(row);
        row=r.removeFromTop(35);enabled.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));presets.setBounds(row.reduced(2));
        row=r.removeFromTop(34);mode.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));stages.setBounds(row.reduced(2));
        footer.setBounds(r.removeFromBottom(24));plot=r.removeFromTop(jlimit(36,100,r.getHeight()/4)).reduced(2);
        int cols=r.getWidth()>480?4:3,rows=(Count+cols-1)/cols;
        for(int i=0;i<Count;++i){int x=i%cols,y=i/cols;auto b=Rectangle<int>(r.getX()+x*r.getWidth()/cols,r.getY()+y*r.getHeight()/rows,(x+1)*r.getWidth()/cols-x*r.getWidth()/cols,(y+1)*r.getHeight()/rows-y*r.getHeight()/rows).reduced(2);names[i].setBounds(b.removeFromTop(17));knobs[i].setBounds(b);}
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto accent=StudioAppearance::accent(StudioAppearance::active());g.fillAll(pal.base.interpolatedWith(pal.panel,.35f));g.setColour(pal.base);g.fillRoundedRectangle(plot.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(plot.toFloat(),5,1);
        auto r=plot.toFloat().reduced(6);if(r.getWidth()<8||r.getHeight()<16)return;
        g.setColour(accent);g.setFont(10.f);g.drawFittedText("LFO  /  "+String(state.v[Rate],2)+" Hz",r.removeFromTop(14).toNearestInt(),Justification::centredRight,1);
        for(int k=1;k<4;++k){g.setColour(pal.edge.withAlpha(.3f));g.drawVerticalLine((int)(r.getX()+k*r.getWidth()/4),r.getY(),r.getBottom());}
        g.drawHorizontalLine((int)r.getCentreY(),r.getX(),r.getRight());
        for(int ch=0;ch<2;++ch){Path path;for(int i=0;i<(int)r.getWidth();++i){float x=r.getX()+i,y=r.getCentreY()-std::sin(i/r.getWidth()*2*MathConstants<float>::pi+ch*state.v[Spread]*MathConstants<float>::pi/180)*r.getHeight()*.45f*state.v[Depth]*.01f;if(i==0)path.startNewSubPath(x,y);else path.lineTo(x,y);}g.setColour(accent.withAlpha(ch?.45f:1.f));g.strokePath(path,PathStrokeType(1.6f));}
    }
private:
    Engine* bank(){switch(target){case Mic:return &p.studioMicMod;case Phone:return &p.studioPhoneMod;case Master:return &p.studioMasterMod;default:return nullptr;}}
    bool readState(Settings& s,bool& on,String& name){if(auto* b=bank()){s=b->get();on=b->enabled();return true;}return p.getStudioPeerModulation(peerId,s,on,name);}
    void sync(){
        enabled.setToggleState(stateEnabled,dontSendNotification);mode.setSelectedId(state.mode+1,dontSendNotification);stages.setSelectedId(state.stages/2,dontSendNotification);
        knobs[Delay].setRange(state.mode==Flanger?.5:8,state.mode==Flanger?8:40,.01);
        for(int i=0;i<Count;++i)knobs[i].setValue(state.v[i],dontSendNotification);
        knobs[Delay].setEnabled(available&&state.mode!=Phaser);knobs[Center].setEnabled(available&&state.mode==Phaser);stages.setEnabled(available&&state.mode==Phaser);repaint();
    }
    void edited(){presets.setSelectedId(0,dontSendNotification);commit();}
    void commit(){if(!available)return;if(auto* b=bank()){b->set(state);b->enable(stateEnabled);}else if(!p.setStudioPeerModulation(peerId,state,stateEnabled))disablePeer();repaint();}
    void disablePeer(){available=false;enabled.setEnabled(false);presets.setEnabled(false);mode.setEnabled(false);stages.setEnabled(false);for(auto& k:knobs)k.setEnabled(false);footer.setText("Participant disconnected.",dontSendNotification);}
    void timerCallback()override{Settings s;bool on=false;String name;if(available&&!readState(s,on,name))disablePeer();}
    SonobusAudioProcessor& p;int target;uint64_t peerId;Settings state;bool stateEnabled=false,available=true;
    Label title,footer;TextButton close;ToggleButton enabled;ComboBox presets,mode,stages;std::array<Slider,Count> knobs;std::array<Label,Count> names;Rectangle<int> plot;
};
inline void launch(Component& anchor,SonobusAudioProcessor& processor,int target,uint64_t peerId=0){
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);auto* p=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,p,target,peerId]{if(!safe||Component::getCurrentlyModalComponent()!=nullptr)return;auto panel=std::make_unique<Panel>(*p,target,peerId);panel->setSize(jmax(180,safe->getWidth()-22),jmin(540,jmax(220,safe->getHeight()-44)));auto& box=CallOutBox::launchAsynchronously(std::move(panel),safe->getLocalBounds().withSizeKeepingCentre(2,2),safe.getComponent(),false);box.setDismissalMouseClicksAreAlwaysConsumed(true);});
}
}
#endif
