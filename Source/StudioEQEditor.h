// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioParametricEQ.h"
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
namespace StudioEQ {
class Editor final : public Component, private Timer {
    struct Peer {String key,name;int index;};
public:
    explicit Editor(SonobusAudioProcessor& proc):p(proc){
        addAndMakeVisible(target);addAndMakeVisible(presets);addAndMakeVisible(enabled);
        addAndMakeVisible(type);addAndMakeVisible(bandSelect);
        addAndMakeVisible(freq);addAndMakeVisible(gain);addAndMakeVisible(q);
        addAndMakeVisible(resetButton);
        target.setTextWhenNothingSelected("Choose EQ target");
        const char* pp[]={"Flat","Telephone","High pass 80 Hz","Podcast","Master (gentle)","Bass boost","Vocal clarity","De-ess EQ","Radio","60 Hz hum cut","50 Hz hum cut"};
        for(int i=0;i<11;++i)presets.addItem(pp[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");
        const char* types[]={"Off","Bell","Low shelf","High shelf","High pass","Low pass","Notch"};
        for(int i=0;i<7;++i){type.addItem(types[i],i+1);bandSelect.addItem("Band "+String(i+1),i+1);}
        enabled.setButtonText("EQ enabled");resetButton.setButtonText("Reset");
        setupSlider(freq,20,20000,1," Hz");freq.setSkewFactorFromMidPoint(1000);
        setupSlider(gain,-24,24,.1," dB");setupSlider(q,.2,12,.01," Q");q.setSkewFactorFromMidPoint(1);
        target.onChange=[this]{load();};
        bandSelect.onChange=[this]{selected=jlimit(0,6,bandSelect.getSelectedId()-1);sync();};
        type.onChange=[this]{a[selected].type=type.getSelectedId()-1;edited();};
        freq.onValueChange=[this]{a[selected].hz=(float)freq.getValue();edited();};
        gain.onValueChange=[this]{a[selected].db=(float)gain.getValue();edited();};
        q.onValueChange=[this]{a[selected].q=(float)q.getValue();edited();};
        enabled.onClick=[this]{commit();repaint();};
        presets.onChange=[this]{if(presets.getSelectedId()>0){a=preset(presets.getSelectedId());enabled.setToggleState(true,dontSendNotification);sync();commit();}};
        resetButton.onClick=[this]{a=flat();enabled.setToggleState(false,dontSendNotification);edited();};
        refreshPeers();target.setSelectedId(1,dontSendNotification);load();
    }
    void setActive(bool on){if(on){refreshPeers();load();startTimer(1000);}else stopTimer();}
    void resized()override{
        auto r=getLocalBounds().reduced(6);auto line=r.removeFromTop(36);
        target.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));presets.setBounds(line.reduced(2));
        line=r.removeFromTop(34);enabled.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));resetButton.setBounds(line.reduced(2));
        auto controls=r.removeFromBottom(114);
        line=controls.removeFromTop(32);bandSelect.setBounds(line.removeFromLeft(line.getWidth()/3).reduced(2));type.setBounds(line.reduced(2));
        line=controls.removeFromTop(40);freq.setBounds(line.removeFromLeft(line.getWidth()/3).reduced(2));gain.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));q.setBounds(line.reduced(2));
        graph=r.reduced(6);
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);
        g.fillAll(pal.base);g.setColour(Colour(0xff090d12));g.fillRect(graph);
        auto r=area();if(r.getWidth()<20||r.getHeight()<20)return;
        g.setFont(11.f);
        for(float f:{20.f,50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f}){
            float x=xAt(f);g.setColour(Colour(0xff273642));g.drawVerticalLine((int)x,r.getY(),r.getBottom());
            if(f==20||f==100||f==1000||f==10000||f==20000){g.setColour(Colours::lightgrey);g.drawText(f>=1000?String(int(f/1000))+"k":String(int(f)),Rectangle<float>(x-14,r.getBottom(),28,16),Justification::centred);}
        }
        for(int db=-24;db<=24;db+=6){float y=yAt(db);g.setColour(Colour(db==0?0xff586b7a:0xff273642));g.drawHorizontalLine((int)y,r.getX(),r.getRight());g.setColour(Colours::lightgrey);g.drawText(String(db),Rectangle<float>(graph.getX(),y-7,28,14),Justification::centredRight);}
        double sr=p.getSampleRate()>100?p.getSampleRate():48000;
        std::array<Coeff,7> cs;for(int i=0;i<7;++i)cs[i]=coefficients(a[i],sr);
        Path curve;
        for(int i=0;i<(int)r.getWidth();++i){float x=r.getX()+i;double f=jmin((double)fAt(x),sr*.475);double db=0;for(auto& cc:cs)db+=response(cc,f,sr);float y=yAt(jlimit(-24.f,24.f,(float)db));if(i==0)curve.startNewSubPath(x,y);else curve.lineTo(x,y);}
        auto col=enabled.getToggleState()?Colour(0xff76e3e6):Colour(0xff7b8790);
        g.setColour(col);g.strokePath(curve,PathStrokeType(2.0f));
        for(int i=0;i<7;++i){auto pt=Point<float>(xAt(a[i].hz),yAt(handleGain(a[i])));auto cc=bandColour(i);g.setColour(cc.withAlpha(a[i].type==Off?.35f:1.f));g.fillEllipse(pt.x-9,pt.y-9,18,18);if(i==selected){g.setColour(Colours::white);g.drawEllipse(pt.x-11,pt.y-11,22,22,1.5f);}g.setColour(Colours::black);g.drawText(String(i+1),Rectangle<float>(pt.x-8,pt.y-8,16,16),Justification::centred);}
        g.setColour(Colours::lightgrey);g.setFont(11.f);
        auto labels=getLocalBounds().reduced(8).removeFromBottom(40);
        g.drawFittedText("Drag points  |  Frequency / gain / Q  |  12 dB/oct cuts",labels,Justification::centred,2);
    }
    void mouseDown(const MouseEvent& ev)override{
        if(!area().contains(ev.position))return;
        float best=1e9;int k=0;for(int i=0;i<7;++i){auto d=ev.position.getDistanceFrom({xAt(a[i].hz),yAt(handleGain(a[i]))});if(d<best){best=d;k=i;}}
        if(best>30)return;selected=k;dragging=true;sync();repaint();
    }
    void mouseDrag(const MouseEvent& ev)override{if(!dragging)return;a[selected].hz=fAt(ev.position.x);if(hasGain(a[selected]))a[selected].db=jlimit(-24.f,24.f,24.f-48.f*(ev.position.y-area().getY())/jmax(1.f,area().getHeight()));sync();edited();}
    void mouseUp(const MouseEvent&)override{dragging=false;}
private:
    static bool hasGain(Band b){return b.type==Bell||b.type==LowShelf||b.type==HighShelf;}
    static float handleGain(Band b){return hasGain(b)?b.db:0.f;}
    static Colour bandColour(int i){static const uint32_t cs[]={0xffe97d75,0xfff0b35f,0xffe9db70,0xff85d88a,0xff6ad9e8,0xff8b9cf0,0xffdf91e0};return Colour(cs[i]);}
    Rectangle<float> area()const{auto r=graph.toFloat().reduced(8);r.removeFromLeft(24);r.removeFromBottom(16);return r;}
    float xAt(float f)const{return area().getX()+area().getWidth()*std::log(jlimit(20.f,20000.f,f)/20.f)/std::log(1000.f);}
    float fAt(float x)const{return 20.f*std::pow(1000.f,jlimit(0.f,1.f,(x-area().getX())/jmax(1.f,area().getWidth())));}
    float yAt(float db)const{return area().getY()+area().getHeight()*(24-jlimit(-24.f,24.f,db))/48.f;}
    static void setupSlider(Slider& s,double lo,double hi,double step,const String& suffix){s.setSliderStyle(Slider::LinearHorizontal);s.setTextBoxStyle(Slider::TextBoxBelow,false,75,17);s.setRange(lo,hi,step);s.setTextValueSuffix(suffix);}
    Bank* bank(){switch(target.getSelectedId()){case 1:return &p.studioMicEQ;case 2:return &p.studioPhoneEQ;case 3:return &p.studioReceiveEQ;default:return nullptr;}}
    bool peerTarget(Peer& out){int i=target.getSelectedId()-4;if(i<0||i>=(int)peers.size())return false;out=peers[i];return true;}
    void sync(){bandSelect.setSelectedId(selected+1,dontSendNotification);type.setSelectedId(a[selected].type+1,dontSendNotification);freq.setValue(a[selected].hz,dontSendNotification);gain.setValue(a[selected].db,dontSendNotification);q.setValue(a[selected].q,dontSendNotification);gain.setEnabled(hasGain(a[selected]));q.setEnabled(a[selected].type==Bell||a[selected].type==HighPass||a[selected].type==LowPass||a[selected].type==Notch);repaint();}
    void load(){bool on=false;if(auto* b=bank()){a=b->get();on=b->enabled();}else{Peer peer;if(!peerTarget(peer)||!p.getStudioPeerEQ(peer.index,peer.key,a,on))a=flat();}enabled.setToggleState(on,dontSendNotification);presets.setSelectedId(0,dontSendNotification);sync();}
    void commit(){if(auto* b=bank())b->set(a,enabled.getToggleState());else{Peer peer;if(peerTarget(peer))p.setStudioPeerEQ(peer.index,peer.key,a,enabled.getToggleState());}}
    void edited(){presets.setSelectedId(0,dontSendNotification);sync();commit();}
    void refreshPeers(){
        std::vector<Peer> next;for(int i=0;i<p.getNumberRemotePeers();++i){auto k=p.getStudioPeerEQKey(i);if(k.isNotEmpty())next.push_back({k,p.getRemotePeerUserName(i),i});}
        bool change=next.size()!=peers.size();if(!change)for(size_t i=0;i<next.size();++i)if(next[i].key!=peers[i].key){change=true;break;}
        if(!change&&target.getNumItems()>0){peers=std::move(next);return;}
        int old=target.getSelectedId();Peer prev;bool wasPeer=peerTarget(prev);peers=std::move(next);target.clear(dontSendNotification);
        target.addItem("Mic / send",1);target.addItem("Phone / send",2);target.addItem("All peers / listen",3);
        int wanted=old>=1&&old<=3?old:1;for(size_t i=0;i<peers.size();++i){target.addItem("Listen: "+(peers[i].name.isEmpty()?String("Peer ")+String((int)i+1):peers[i].name),(int)i+4);if(wasPeer&&prev.key==peers[i].key)wanted=(int)i+4;}
        target.setSelectedId(wanted,dontSendNotification);load();
    }
    void timerCallback()override{refreshPeers();}
    SonobusAudioProcessor& p;Settings a=flat();std::vector<Peer> peers;
    ComboBox target,presets,type,bandSelect;ToggleButton enabled;TextButton resetButton;Slider freq,gain,q;Rectangle<int> graph;int selected=3;bool dragging=false;
};
}
#endif
