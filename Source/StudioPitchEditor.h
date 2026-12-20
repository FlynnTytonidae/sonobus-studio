// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioPitch {
class Panel final:public Component,private Timer {
public:
    Panel(SonobusAudioProcessor& proc,int t,uint64_t id):p(proc),target(t),peerId(id){
        String name;available=p.getStudioPitch(target,peerId,state,stateEnabled,live,name);
        title.setText("PITCH CORRECTION / "+name,dontSendNotification);title.setFont(14.f);addAndMakeVisible(title);
        close.setButtonText("Rack");addAndMakeVisible(close);
        power.setButtonText("Enabled");power.onClick=[this]{stateEnabled=power.getToggleState();commit();};addAndMakeVisible(power);
        const char* ps[]={"Balanced","Natural Vocal","Studio Vocal","Pop Tight","Hard Tune","Gentle Speech","Minor Robot","Octave Up","Octave Down","Parallel Robot"};
        for(int i=0;i<10;++i)presets.addItem(ps[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");presets.onChange=[this]{if(auto id=presets.getSelectedId()){auto old=state;state=preset(id);state.root=old.root;state.range=old.range;state.mask=old.mask;state.v[Reference]=old.v[Reference];if(id!=7)state.scale=old.scale;stateEnabled=true;sync();commit();}};addAndMakeVisible(presets);
        for(int i=0;i<12;++i)root.addItem(noteName(i),i+1);
        const char* scales[]={"Chromatic","Major","Natural minor","Harmonic minor","Major pentatonic","Minor pentatonic","Dorian","Mixolydian","Custom notes"};
        for(int i=0;i<9;++i)scale.addItem(scales[i],i+1);
        root.onChange=[this]{state.root=root.getSelectedId()-1;edited();};scale.onChange=[this]{state.scale=scale.getSelectedId()-1;edited();};
        addAndMakeVisible(root);addAndMakeVisible(scale);
        range.addItem("Low voice",1);range.addItem("Mid / general",2);range.addItem("High voice",3);range.onChange=[this]{state.range=range.getSelectedId()-1;edited();};addAndMakeVisible(range);
        for(int i=0;i<12;++i){auto& b=notes[i];b.setClickingTogglesState(true);b.onClick=[this,i]{if(state.scale!=Custom){state.mask=mask(state);state.scale=Custom;}state.mask^=1<<i;if(!state.mask)state.mask=1<<i;edited();};addAndMakeVisible(b);}
        const char* names[]={"Strength","Retune speed","Humanize","Wet mix","Transpose","A4 reference"};
        const char* units[]={" %"," ms"," %"," %"," st"," Hz"};
        const float lo[]={0,1,0,0,-12,415},hi[]={100,300,100,100,12,466};
        for(int i=0;i<Count;++i){auto& k=knobs[i];labels[i].setText(names[i],dontSendNotification);labels[i].setFont(12.f);labels[i].setJustificationType(Justification::centred);addAndMakeVisible(labels[i]);k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);k.setTextBoxStyle(Slider::TextBoxBelow,false,72,20);k.setRange(lo[i],hi[i],i==Reference?.1:1);k.setTextValueSuffix(units[i]);if(i==Retune)k.setSkewFactorFromMidPoint(35);k.onValueChange=[this,i]{state.v[i]=(float)knobs[i].getValue();edited(false);};addAndMakeVisible(k);}
        footer.setFont(11.f);footer.setJustificationType(Justification::centred);addAndMakeVisible(footer);
        sync();if(!available)disable();startTimerHz(12);
    }
    void setRackReturn(std::function<void()> cb){close.onClick=std::move(cb);}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto row=r.removeFromTop(32);close.setBounds(row.removeFromRight(65).reduced(1));title.setBounds(row);
        row=r.removeFromTop(34);power.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2));presets.setBounds(row.reduced(2));
        row=r.removeFromTop(34);root.setBounds(row.removeFromLeft(row.getWidth()/4).reduced(1));scale.setBounds(row.removeFromLeft(row.getWidth()*3/5).reduced(1));range.setBounds(row.reduced(1));
        for(int j=0;j<2;++j){row=r.removeFromTop(30);for(int i=0;i<6;++i)notes[j*6+i].setBounds(row.removeFromLeft(row.getWidth()/(6-i)).reduced(1));}
        meterBox=r.removeFromTop(86).reduced(1);footer.setBounds(r.removeFromBottom(30));
        int cols=r.getWidth()>480?6:3,rows=(Count+cols-1)/cols;
        for(int i=0;i<Count;++i){int x=i%cols,y=i/cols;auto b=Rectangle<int>(r.getX()+x*r.getWidth()/cols,r.getY()+y*r.getHeight()/rows,(x+1)*r.getWidth()/cols-x*r.getWidth()/cols,(y+1)*r.getHeight()/rows-y*r.getHeight()/rows).reduced(2);labels[i].setBounds(b.removeFromTop(17));knobs[i].setBounds(b);}
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto accent=StudioAppearance::accent(StudioAppearance::active());
        g.fillAll(pal.base.interpolatedWith(pal.panel,.35f));g.setColour(pal.base);g.fillRoundedRectangle(meterBox.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(meterBox.toFloat(),5,1);
        auto r=meterBox.reduced(7);auto top=r.removeFromTop(28);g.setFont(20.f);g.setColour(accent);
        g.drawFittedText(live.hz>0?noteName((int)std::round(live.detected),true)+"  >  "+noteName((int)std::round(live.target),true):"No voiced note",top,Justification::centred,1);
        g.setFont(11.f);g.setColour(Colours::lightgrey);g.drawFittedText(live.hz>0?String(live.hz,1)+" Hz   /   "+String(live.confidence*100,0)+"% confidence   /   "+String(live.cents,0)+" cents":"Sing or speak a sustained note",r.removeFromTop(16),Justification::centred,1);
        auto bar=r.reduced(5,3).toFloat();if(bar.getWidth()<4)return;g.setColour(pal.edge);g.drawRect(bar,1);float center=bar.getCentreX();g.drawVerticalLine((int)center,bar.getY(),bar.getBottom());
        float x=center+jlimit(-1.f,1.f,live.cents/100.f)*bar.getWidth()*.5f;
        g.setColour(accent);g.fillRect(jmin(center,x),bar.getY()+2,std::abs(x-center),jmax(1.f,bar.getHeight()-4));
    }
private:
    static String noteName(int n,bool octave=false){static const char* ns[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};return String(ns[(n%12+12)%12])+(octave?String((int)std::floor(n/12.f)-1):String());}
    void sync(){power.setToggleState(stateEnabled,dontSendNotification);root.setSelectedId(state.root+1,dontSendNotification);scale.setSelectedId(state.scale+1,dontSendNotification);range.setSelectedId(state.range+1,dontSendNotification);for(int i=0;i<12;++i){notes[i].setButtonText(noteName(state.root+i));notes[i].setToggleState((mask(state)&(1<<i))!=0,dontSendNotification);}for(int i=0;i<Count;++i)knobs[i].setValue(state.v[i],dontSendNotification);repaint();}
    void edited(bool redraw=true){presets.setSelectedId(0,dontSendNotification);if(redraw)sync();commit();}
    void commit(){if(available&&!p.setStudioPitch(target,peerId,state,stateEnabled))disable();repaint();}
    void disable(){available=false;power.setEnabled(false);presets.setEnabled(false);root.setEnabled(false);scale.setEnabled(false);range.setEnabled(false);for(auto& b:notes)b.setEnabled(false);for(auto& k:knobs)k.setEnabled(false);footer.setText("Participant disconnected.",dontSendNotification);}
    void timerCallback()override{if(!available)return;Settings s;bool on=false;String name;if(!p.getStudioPitch(target,peerId,s,on,live,name)){disable();return;}footer.setText(stateEnabled?"Voice / solo instrument  |  ~45 ms insert delay":"Bypassed / no added delay",dontSendNotification);repaint();}
    SonobusAudioProcessor& p;int target;uint64_t peerId;Settings state;Meter live;bool available=false,stateEnabled=false;Label title,footer;TextButton close;ToggleButton power;ComboBox presets,root,scale,range;std::array<TextButton,12> notes;std::array<Slider,Count> knobs;std::array<Label,Count> labels;Rectangle<int> meterBox;
};
}
#endif
