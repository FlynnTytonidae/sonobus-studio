// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioReverb {
class Panel final:public Component {
public:
    Panel(SonobusAudioProcessor& processor,bool input):p(processor),inputMode(input),engine(input?p.studioInputVerb:p.studioOutputVerb){
        title.setText(input?"STUDIO REVERB / INPUT SEND":"STUDIO REVERB / OUTPUT",dontSendNotification);title.setFont(14.f);addAndMakeVisible(title);
        close.setButtonText("Close");close.onClick=[this]{if(auto* c=findParentComponentOfClass<CallOutBox>())c->dismiss();};addAndMakeVisible(close);
        advanced.setButtonText("Studio engine");advanced.setToggleState(engine.enabled(),dontSendNotification);advanced.onClick=[this]{engine.enable(advanced.getToggleState());if(!inputMode&&advanced.getToggleState())p.setMainReverbEnabled(true);};addAndMakeVisible(advanced);
        const char* names[]={"Default","Small Room","Vocal Plate","Concert Hall","Cathedral","Ambient","Podcast Room","Bathroom","Dark Chamber","Infinite Space"};
        for(int i=0;i<10;++i)presets.addItem(names[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");presets.onChange=[this]{if(presets.getSelectedId()>0){engine.set(preset(presets.getSelectedId()));engine.enable(true);advanced.setToggleState(true,dontSendNotification);if(!inputMode)p.setMainReverbEnabled(true);sync();}};addAndMakeVisible(presets);
        const char* labels[]={"Size","Decay","Pre-delay","Diffusion","Damping","Low cut","High cut","Bass decay","Crossover","Mod depth","Mod rate","Stereo width","Early","Wet"};
        const char* units[]={" %"," s"," ms"," %"," Hz"," Hz"," Hz"," x"," Hz"," ms"," Hz"," %"," %"," %"};
        const float lo[]={0,.15f,0,0,500,20,1000,.25f,60,0,.05f,0,0,0};
        const float hi[]={100,15,150,100,18000,2000,20000,3,2000,5,4,150,100,100};
        auto vals=engine.get();
        for(int i=0;i<Count;++i){
            auto& s=knobs[i];auto& label=namesLabel[i];label.setText(labels[i],dontSendNotification);label.setFont(12.f);label.setJustificationType(Justification::centred);addAndMakeVisible(label);
            s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);s.setTextBoxStyle(Slider::TextBoxBelow,false,65,19);s.setRange(lo[i],hi[i],(i==Decay||i==Bass||i==ModDepth||i==ModRate)?.01:1);s.setTextValueSuffix(units[i]);s.setValue(vals[i],dontSendNotification);
            if(i==Decay||i==LowCut||i==HighCut||i==Damping||i==Cross)s.setSkewFactorFromMidPoint(std::sqrt(lo[i]*hi[i]));
            s.onValueChange=[this]{Values v;for(int k=0;k<Count;++k)v[k]=(float)knobs[k].getValue();engine.set(v);presets.setSelectedId(0,dontSendNotification);repaint();};addAndMakeVisible(s);
        }
        footer.setText(input?"Set Input Reverb Send in the mic FX to hear the effect.":"Uses the existing monitor reverb sends. Dry audio is unchanged.",dontSendNotification);footer.setFont(11.f);footer.setJustificationType(Justification::centred);addAndMakeVisible(footer);
    }
    void sync(){auto v=engine.get();for(int i=0;i<Count;++i)knobs[i].setValue(v[i],dontSendNotification);repaint();}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto top=r.removeFromTop(30);close.setBounds(top.removeFromRight(60));title.setBounds(top);
        top=r.removeFromTop(36);advanced.setBounds(top.removeFromLeft(top.getWidth()/2).reduced(2));presets.setBounds(top.reduced(2));
        footer.setBounds(r.removeFromBottom(32));plot=r.removeFromTop(jlimit(48,100,r.getHeight()/5)).reduced(2);
        int cols=r.getWidth()>480?7:4,rows=(Count+cols-1)/cols;
        for(int i=0;i<Count;++i){int x=i%cols,y=i/cols;auto b=Rectangle<int>(r.getX()+x*r.getWidth()/cols,r.getY()+y*r.getHeight()/rows,(x+1)*r.getWidth()/cols-x*r.getWidth()/cols,(y+1)*r.getHeight()/rows-y*r.getHeight()/rows).reduced(2);namesLabel[i].setBounds(b.removeFromTop(17));knobs[i].setBounds(b);}
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto accent=StudioAppearance::accent(StudioAppearance::active());g.fillAll(pal.base.interpolatedWith(pal.panel,.35f));g.setColour(pal.base);g.fillRoundedRectangle(plot.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(plot.toFloat(),5,1);
        auto r=plot.toFloat().reduced(6);auto v=engine.get();if(r.getWidth()<5)return;
        for(int k=1;k<5;++k){g.setColour(pal.edge.withAlpha(.25f));g.drawVerticalLine((int)(r.getX()+r.getWidth()*k/5),r.getY(),r.getBottom());}
        Path trace;trace.startNewSubPath(r.getX(),r.getBottom());
        float span=jmax(1.f,v[Decay]*1.25f+v[PreDelay]*.001f);
        for(int i=0;i<(int)r.getWidth();++i){float t=span*i/r.getWidth()-v[PreDelay]*.001f;float amp=t<0?0.f:std::exp(-6.9078f*t/v[Decay]);float y=r.getBottom()-r.getHeight()*.8f*amp*v[Wet]*.01f;trace.lineTo(r.getX()+i,y);}
        g.setColour(accent);g.strokePath(trace,PathStrokeType(1.7f));g.setFont(10.f);g.drawText("DECAY ENVELOPE  /  "+String(v[Decay],2)+" s",r.toNearestInt().removeFromTop(14),Justification::centredRight);
    }
private:
    SonobusAudioProcessor& p;bool inputMode;Engine& engine;Label title,footer;TextButton close;ToggleButton advanced;ComboBox presets;std::array<Slider,Count> knobs;std::array<Label,Count> namesLabel;Rectangle<int> plot;
};
inline void launch(Component& anchor,SonobusAudioProcessor& processor,bool input){
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);auto* p=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,p,input]{if(!safe||Component::getCurrentlyModalComponent()!=nullptr)return;auto panel=std::make_unique<Panel>(*p,input);panel->setSize(jmax(180,safe->getWidth()-22),jmin(560,jmax(220,safe->getHeight()-44)));auto& box=CallOutBox::launchAsynchronously(std::move(panel),safe->getLocalBounds().withSizeKeepingCentre(2,2),safe.getComponent(),false);box.setDismissalMouseClicksAreAlwaysConsumed(true);});
}
}
#endif
