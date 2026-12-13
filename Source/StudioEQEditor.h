// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioParametricEQ.h"
#include "SonobusPluginProcessor.h"
#include "StudioAppearance.h"
#include "StudioVisualizerTap.h"
#if JUCE_ANDROID
namespace StudioEQ {
class Editor final : public Component, private Timer {
public:
    explicit Editor(SonobusAudioProcessor& proc,int sourceId,const String& key={},uint64_t id=0):p(proc),targetId(sourceId),peerKey(key),peerId(id){
        addAndMakeVisible(target);addAndMakeVisible(presets);addAndMakeVisible(enabled);
        addAndMakeVisible(type);addAndMakeVisible(bandSelect);
        addAndMakeVisible(freq);addAndMakeVisible(gain);addAndMakeVisible(q);
        addAndMakeVisible(resetButton);addAndMakeVisible(done);done.setButtonText("Close");done.onClick=[this]{if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();};
        for(int i=0;i<3;++i){controlLabels[i].setText(i==0?"Frequency":i==1?"Gain":"Bandwidth / Q",dontSendNotification);controlLabels[i].setJustificationType(Justification::centred);controlLabels[i].setFont(12.f);addAndMakeVisible(controlLabels[i]);}
        target.setFont(15.f);target.setJustificationType(Justification::centredLeft);target.setMinimumHorizontalScale(.65f);
        const char* pp[]={"Flat","Telephone","High pass 80 Hz","Podcast","Master (gentle)","Bass boost","Vocal clarity","De-ess EQ","Radio","60 Hz hum cut","50 Hz hum cut"};
        for(int i=0;i<11;++i)presets.addItem(pp[i],i+1);
        presets.setTextWhenNothingSelected("Presets / custom");
        const char* types[]={"Off","Bell","Low shelf","High shelf","High pass","Low pass","Notch"};
        for(int i=0;i<7;++i){type.addItem(types[i],i+1);bandSelect.addItem("Band "+String(i+1),i+1);}
        enabled.setButtonText("EQ enabled");resetButton.setButtonText("Reset");
        setupSlider(freq,20,20000,1," Hz");freq.setSkewFactorFromMidPoint(1000);
        setupSlider(gain,-24,24,.1," dB");setupSlider(q,.2,12,.01," Q");q.setSkewFactorFromMidPoint(1);
        bandSelect.onChange=[this]{selected=jlimit(0,6,bandSelect.getSelectedId()-1);sync();};
        type.onChange=[this]{a[selected].type=type.getSelectedId()-1;edited();};
        freq.onValueChange=[this]{a[selected].hz=(float)freq.getValue();edited();};
        gain.onValueChange=[this]{a[selected].db=(float)gain.getValue();edited();};
        q.onValueChange=[this]{a[selected].q=(float)q.getValue();edited();};
        enabled.onClick=[this]{commit();repaint();};
        presets.onChange=[this]{if(presets.getSelectedId()>0){a=preset(presets.getSelectedId());enabled.setToggleState(true,dontSendNotification);sync();commit();}};
        resetButton.onClick=[this]{a=flat();enabled.setToggleState(false,dontSendNotification);edited();};
        refreshTarget();load();
    }
    ~Editor()override{setActive(false);}
    void setRackReturn(std::function<void()> cb){done.setButtonText("Rack");done.onClick=std::move(cb);}
    void setActive(bool on){
        if(active==on)return;active=on;
        if(on){refreshTarget();load();startTimerHz(20);}
        else{stopTimer();StudioVisualizer::Tap::instance(6).select(0);StudioVisualizer::Tap::instance(6).selectPeer(0);}
    }
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto line=r.removeFromTop(32);
        done.setBounds(line.removeFromRight(61).reduced(2));target.setBounds(line.reduced(2));
        line=r.removeFromTop(36);presets.setBounds(line.reduced(2));
        line=r.removeFromTop(34);enabled.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));resetButton.setBounds(line.reduced(2));
        auto controls=r.removeFromBottom(juce::jmin(166,juce::jmax(112,r.getHeight()/3)));
        line=controls.removeFromTop(32);bandSelect.setBounds(line.removeFromLeft(line.getWidth()/3).reduced(2));type.setBounds(line.reduced(2));
        line=controls.removeFromTop(19);for(int i=0;i<3;++i)controlLabels[i].setBounds(line.removeFromLeft(line.getWidth()/(3-i)));
        line=controls.removeFromTop(juce::jmax(30,controls.getHeight()-22));freq.setBounds(line.removeFromLeft(line.getWidth()/3).reduced(2));gain.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));q.setBounds(line.reduced(2));
        graph=r.reduced(6);
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);
        auto accent=StudioAppearance::accent(StudioAppearance::active());
        g.fillAll(pal.base.interpolatedWith(pal.panel,.38f));g.setColour(pal.base);g.fillRoundedRectangle(graph.toFloat(),5);g.setColour(pal.edge.withAlpha(.5f));g.drawRoundedRectangle(graph.toFloat(),5,1);
        auto r=area();if(r.getWidth()<20||r.getHeight()<20)return;
        g.setFont(11.f);
        for(float f:{20.f,50.f,100.f,200.f,500.f,1000.f,2000.f,5000.f,10000.f,20000.f}){
            float x=xAt(f);g.setColour(pal.edge.withAlpha(.27f));g.drawVerticalLine((int)x,r.getY(),r.getBottom());
            if(f==20||f==100||f==1000||f==10000||f==20000){g.setColour(Colours::lightgrey);g.drawText(f>=1000?String(int(f/1000))+"k":String(int(f)),Rectangle<float>(x-14,r.getBottom(),28,16),Justification::centred);}
        }
        for(int db=-24;db<=24;db+=6){float y=yAt(db);g.setColour(pal.edge.withAlpha(db==0?.9f:.27f));g.drawHorizontalLine((int)y,r.getX(),r.getRight());g.setColour(Colours::lightgrey);g.drawText(String(db),Rectangle<float>(graph.getX(),y-7,28,14),Justification::centredRight);}
        double sr=p.getSampleRate()>100?p.getSampleRate():48000;
        if(spectrumFilled==fftN){
            Path sp;
            for(int i=0;i<(int)r.getWidth();++i){
                float x=r.getX()+i,bin=jlimit(0.f,float(fftN/2-2),fAt(x)*fftN/fftRate);
                int k=(int)bin;float db=spectrum[k]+(spectrum[k+1]-spectrum[k])*(bin-k);
                float y=r.getBottom()-r.getHeight()*jlimit(0.f,1.f,(db+90)/90);
                if(i==0)sp.startNewSubPath(x,y);else sp.lineTo(x,y);
            }
            sp.lineTo(r.getRight(),r.getBottom());sp.lineTo(r.getX(),r.getBottom());sp.closeSubPath();
            g.setColour(accent.withAlpha(.23f));g.fillPath(sp);
        }
        std::array<Coeff,7> cs;for(int i=0;i<7;++i)cs[i]=coefficients(a[i],sr);
        Path curve;
        for(int i=0;i<(int)r.getWidth();++i){float x=r.getX()+i;double f=jmin((double)fAt(x),sr*.475);double db=0;for(auto& cc:cs)db+=response(cc,f,sr);float y=yAt(jlimit(-24.f,24.f,(float)db));if(i==0)curve.startNewSubPath(x,y);else curve.lineTo(x,y);}
        // Individual band response curves, behind the combined response.
        for(int k=0;k<7;++k){if(a[k].type==Off)continue;Path bp;for(int i=0;i<(int)r.getWidth();++i){float x=r.getX()+i;double f=jmin((double)fAt(x),sr*.475);float y=yAt((float)response(cs[k],f,sr));if(i==0)bp.startNewSubPath(x,y);else bp.lineTo(x,y);}g.setColour(bandColour(k).withAlpha(k==selected?.72f:.28f));g.strokePath(bp,PathStrokeType(k==selected?1.6f:1.f));}
        auto col=enabled.getToggleState()?accent.brighter(.55f):pal.edge;
        g.setColour(col);g.strokePath(curve,PathStrokeType(2.0f));
        for(int i=0;i<7;++i){auto pt=Point<float>(xAt(a[i].hz),yAt(handleGain(a[i])));auto cc=bandColour(i);g.setColour(cc.withAlpha(a[i].type==Off?.35f:1.f));g.fillEllipse(pt.x-9,pt.y-9,18,18);if(i==selected){g.setColour(Colours::white);g.drawEllipse(pt.x-11,pt.y-11,22,22,1.5f);}g.setColour(Colours::black);g.drawText(String(i+1),Rectangle<float>(pt.x-8,pt.y-8,16,16),Justification::centred);}
        g.setColour(Colours::lightgrey);g.setFont(11.f);
        auto labels=getLocalBounds().reduced(8).removeFromBottom(22);
        g.drawFittedText("POST EQ  /  Spectrum −90 to 0 dBFS   |   Curve ±24 dB",labels,Justification::centred,2);
    }
    void mouseDown(const MouseEvent& ev)override{
        if(!available||!area().contains(ev.position))return;
        float best=1e9;int k=0;for(int i=0;i<7;++i){auto d=ev.position.getDistanceFrom({xAt(a[i].hz),yAt(handleGain(a[i]))});if(d<best){best=d;k=i;}}
        if(best>30)return;selected=k;dragging=true;sync();repaint();
    }
    void mouseDrag(const MouseEvent& ev)override{if(!dragging||!available)return;a[selected].hz=fAt(ev.position.x);if(hasGain(a[selected]))a[selected].db=jlimit(-24.f,24.f,24.f-48.f*(ev.position.y-area().getY())/jmax(1.f,area().getHeight()));sync();edited();}
    void mouseUp(const MouseEvent&)override{dragging=false;}
private:
    static bool hasGain(Band b){return b.type==Bell||b.type==LowShelf||b.type==HighShelf;}
    static float handleGain(Band b){return hasGain(b)?b.db:0.f;}
    static Colour bandColour(int i){static const uint32_t cs[]={0xffe97d75,0xfff0b35f,0xffe9db70,0xff85d88a,0xff6ad9e8,0xff8b9cf0,0xffdf91e0};return Colour(cs[i]);}
    Rectangle<float> area()const{auto r=graph.toFloat().reduced(8);r.removeFromLeft(24);r.removeFromBottom(16);return r;}
    float xAt(float f)const{return area().getX()+area().getWidth()*std::log(jlimit(20.f,20000.f,f)/20.f)/std::log(1000.f);}
    float fAt(float x)const{return 20.f*std::pow(1000.f,jlimit(0.f,1.f,(x-area().getX())/jmax(1.f,area().getWidth())));}
    float yAt(float db)const{return area().getY()+area().getHeight()*(24-jlimit(-24.f,24.f,db))/48.f;}
    static void setupSlider(Slider& s,double lo,double hi,double step,const String& suffix){s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);s.setTextBoxStyle(Slider::TextBoxBelow,false,75,17);s.setRange(lo,hi,step);s.setTextValueSuffix(suffix);}
    Bank* bank(){switch(targetId){case 1:return &p.studioMicEQ;case 2:return &p.studioPhoneEQ;case 3:return &p.studioReceiveEQ;default:return nullptr;}}
    int findPeer()const{if(targetId!=4||peerKey.isEmpty())return -1;for(int i=0;i<p.getNumberRemotePeers();++i)if(p.getStudioPeerEQKey(i)==peerKey&&(!peerId||p.getStudioPeerAnalyzerId(i,peerKey)==peerId))return i;return -1;}
    void sync(){bandSelect.setSelectedId(selected+1,dontSendNotification);type.setSelectedId(a[selected].type+1,dontSendNotification);freq.setValue(a[selected].hz,dontSendNotification);gain.setValue(a[selected].db,dontSendNotification);q.setValue(a[selected].q,dontSendNotification);gain.setEnabled(available&&hasGain(a[selected]));q.setEnabled(available&&(a[selected].type==Bell||a[selected].type==HighPass||a[selected].type==LowPass||a[selected].type==Notch));repaint();}
    void load(){if(active)selectSpectrum();bool on=false;if(auto* b=bank()){a=b->get();on=b->enabled();}else{int i=findPeer();if(i<0||!p.getStudioPeerEQ(i,peerKey,a,on))a=flat();}enabled.setToggleState(on,dontSendNotification);presets.setSelectedId(0,dontSendNotification);sync();}
    void commit(){if(!available)return;if(auto* b=bank())b->set(a,enabled.getToggleState());else{int i=findPeer();if(i>=0)p.setStudioPeerEQ(i,peerKey,a,enabled.getToggleState());}}
    void edited(){presets.setSelectedId(0,dontSendNotification);sync();commit();}
    void refreshTarget(){
        int i=findPeer();bool present=targetId!=4||i>=0;
        String name=targetId==1?"Microphone / send":targetId==2?"Phone audio / send":targetId==3?"Master output":present?"Listen: "+p.getRemotePeerUserName(i):"Peer disconnected";
        target.setText(name,dontSendNotification);target.setTooltip(name);
        bool changed=available!=present;available=present;
        for(auto* ctl:std::initializer_list<Component*>{&presets,&enabled,&resetButton,&bandSelect,&type,&freq})ctl->setEnabled(available);
        if(changed){dragging=false;load();}
    }
    static constexpr int fftN=2048;
    void selectSpectrum(){
        int src=targetId==1?1:targetId==2?2:targetId==3?4:6;
        auto& tap=StudioVisualizer::Tap::instance(6);tap.selectPeer(targetId==4?p.getStudioPeerAnalyzerId(findPeer(),peerKey):0);
        token=StudioVisualizer::Tap::instance(6).select(src);
        spectrumPos=spectrumFilled=0;empty=0;spectrum.fill(-90);
    }
    void timerCallback()override{
        if(++ticks%20==0&&targetId==4){refreshTarget();StudioVisualizer::Tap::instance(6).selectPeer(p.getStudioPeerAnalyzerId(findPeer(),peerKey));}
        auto got=StudioVisualizer::Tap::instance(6).drain(token,[this](const StudioVisualizer::Tap::Frame& f){
            if(f.rate!=fftRate){fftRate=f.rate;spectrumPos=spectrumFilled=0;}
            samples[spectrumPos]=(std::abs(f.l)>std::abs(f.r)?f.l:f.r);
            spectrumPos=(spectrumPos+1)%fftN;spectrumFilled=jmin(fftN,spectrumFilled+1);
        });
        if(got==0){if(++empty==7){spectrumFilled=0;repaint();}return;}empty=0;
        if(spectrumFilled<fftN)return;
        for(int i=0;i<fftN;++i)fft[i]={samples[(spectrumPos+i)%fftN]*(.5f-.5f*std::cos(2.f*MathConstants<float>::pi*i/(fftN-1))),0};
        for(int i=1,j=0;i<fftN;++i){int bit=fftN>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(fft[i],fft[j]);}
        for(int len=2;len<=fftN;len*=2){auto step=std::polar(1.f,-2.f*MathConstants<float>::pi/len);for(int i=0;i<fftN;i+=len){std::complex<float> z(1,0);for(int j=0;j<len/2;++j){auto u=fft[i+j],v=fft[i+j+len/2]*z;fft[i+j]=u+v;fft[i+j+len/2]=u-v;z*=step;}}}
        for(int i=0;i<fftN/2;++i)spectrum[i]=jmax(spectrum[i]-3.f,Decibels::gainToDecibels(std::abs(fft[i])*4.f/fftN,-90.f));
        repaint();
    }
    bool active=false;uint32_t token=0;int ticks=0,empty=0,spectrumPos=0,spectrumFilled=0;float fftRate=48000;
    std::array<float,fftN> samples{};std::array<float,fftN/2> spectrum{};std::array<std::complex<float>,fftN> fft{};
    SonobusAudioProcessor& p;const int targetId;const String peerKey;const uint64_t peerId;bool available=true;Settings a=flat();
    Label target;ComboBox presets,type,bandSelect;ToggleButton enabled;TextButton resetButton,done;std::array<Label,3> controlLabels;Slider freq,gain,q;Rectangle<int> graph;int selected=3;bool dragging=false;
};
// Close the old mixer callout before opening an editor-owned EQ callout.
// The deferred callback checks the editor lifetime, not the old FX component.
inline void launch(Component& anchor,SonobusAudioProcessor& processor,int targetId,const String& peerKey={}) {
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();
    if(!parent)parent=dynamic_cast<AudioProcessorEditor*>(&anchor);
    if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);
    auto* proc=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,proc,targetId,peerKey]{
        if(!safe || Component::getCurrentlyModalComponent()!=nullptr)return;
        auto panel=std::make_unique<Editor>(*proc,targetId,peerKey);
        panel->setSize(jmax(160,safe->getWidth()-22),jmax(220,safe->getHeight()-48));
        panel->setActive(true);
        auto anchor=safe->getLocalBounds().withSizeKeepingCentre(2,2);
        auto& box=CallOutBox::launchAsynchronously(std::move(panel),anchor,safe.getComponent(),false);
        box.setDismissalMouseClicksAreAlwaysConsumed(true);
    });
}
}
#endif
