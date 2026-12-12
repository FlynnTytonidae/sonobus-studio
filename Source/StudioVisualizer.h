// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioVisualizerTap.h"
#include "StudioAppearance.h"
#if JUCE_ANDROID
#include <array>
#include <complex>
namespace StudioVisualizer {
class Panel final : public juce::Component, private juce::Timer {
    static constexpr int N=2048, W=128,H=96;
public:
    Panel(int slotIndex=0,int initialMode=1): waterfall(juce::Image::RGB,W,H,true),slot(slotIndex) {
        using namespace juce;
        title.setText("SIGNAL / "+String(slot+1),dontSendNotification);
        title.setFont(13.0f);addAndMakeVisible(title);
        const char* sources[]={"Microphone (post FX)","Phone audio","Outgoing mix","Incoming mix","Final output"};
        for(int i=0;i<5;++i)source.addItem(sources[i],i+1);
        const char* modes[]={"Spectrum","Spectrogram","Waveform","Stereo vectorscope","Level meters","Phase correlation"};
        for(int i=0;i<6;++i)mode.addItem(modes[i],i+1);
        source.setSelectedId(initialMode==6?4:initialMode==5?5:3,dontSendNotification);mode.setSelectedId(initialMode,dontSendNotification);
        addAndMakeVisible(source);addAndMakeVisible(mode);
        freeze.setButtonText("Freeze");freeze.setClickingTogglesState(true);addAndMakeVisible(freeze);
        clear.setButtonText("Clear");addAndMakeVisible(clear);
        source.onChange=[this]{token=Tap::instance(slot).select(active && !freeze.getToggleState()?source.getSelectedId():0);reset();};
        mode.onChange=[this]{reset();};
        clear.onClick=[this]{reset();};
        freeze.onClick=[this]{
            token=Tap::instance(slot).select(active && !freeze.getToggleState()?source.getSelectedId():0);
            if(!freeze.getToggleState()) {filled=0;pos=0;}
        };
        token=0;
        for(int i=0;i<N;++i)window[i]=0.5f-0.5f*std::cos(2.0f*MathConstants<float>::pi*i/(N-1));
        reset();
    }
    ~Panel() override {setActive(false);}
    void setActive(bool on) {
        if(active==on)return;
        active=on;
        token=Tap::instance(slot).select(on && !freeze.getToggleState()?source.getSelectedId():0);
        if(on){if(!freeze.getToggleState())reset();startTimerHz(refresh);}else stopTimer();
    }
    void configure(int theme,int hz,int range,bool fill) {
        bool changed=theme!=plotTheme || range!=floorDb;
        plotTheme=theme;refresh=hz;floorDb=range;filledCurve=fill;
        if(changed) {spectrum.fill(-120);waterfall.clear(waterfall.getBounds(),juce::Colours::black);}
        if(active)startTimerHz(refresh);repaint();
    }
    static StudioAppearance::Palette instrumentPalette(int id) {
        using juce::Colour;
        if(id==6){auto a=StudioAppearance::accent(StudioAppearance::active());return {juce::Colours::black,juce::Colours::black,a.darker(0.8f),a,a.brighter(.25f)};}
        if(id==2)return {Colour(0xff07120b),Colour(0xff122219),Colour(0xff416a47),Colour(0xff83f08b),Colour(0xffc9e887)};
        if(id==3)return {Colour(0xff140e08),Colour(0xff292016),Colour(0xff6f5536),Colour(0xffffc16c),Colour(0xffe6e0b7)};
        if(id==4)return {Colour(0xff070c16),Colour(0xff182336),Colour(0xff465e80),Colour(0xff64c8ff),Colour(0xffd08ef6)};
        if(id==5)return {Colour(0xff090909),Colour(0xff202020),Colour(0xff686868),Colour(0xffeeeeee),Colour(0xffaaaaaa)};
        auto p=StudioAppearance::palette(StudioAppearance::active().theme);p.primary=StudioAppearance::accent(StudioAppearance::active());return p;
    }
    void setWall(bool b,int index){if(wallMode!=b)waterfall.clear(waterfall.getBounds(),juce::Colours::black);wallMode=b;wallIndex=index;setCompact(b);title.setVisible(!b);resized();repaint();}
    void setCompact(bool b) {
        if(compact==b)return;compact=b;
        for(auto* x:std::initializer_list<juce::Component*>{&source,&mode,&freeze,&clear})x->setVisible(!b);
        title.setText(b?mode.getText()+" / "+source.getText():"SIGNAL / "+juce::String(slot+1),juce::dontSendNotification);
        resized();repaint();
    }
    void resized() override {
        auto r=getLocalBounds().reduced(compact?4:7);
        if(wallMode){plot=getLocalBounds();readout={};return;}
        title.setBounds(r.removeFromTop(compact?20:26));
        if(compact){readout=r.removeFromBottom(17);plot=r.reduced(1);return;}
        auto controls=r.removeFromTop(33);
        source.setBounds(controls.removeFromLeft(controls.getWidth()/2).reduced(2));
        mode.setBounds(controls.reduced(2));
        auto buttons=r.removeFromBottom(33);
        freeze.setBounds(buttons.removeFromLeft(buttons.getWidth()/2).reduced(2));
        clear.setBounds(buttons.reduced(2));
        readout=r.removeFromBottom(23);
        plot=r.reduced(3);
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        auto pal=instrumentPalette(wallMode?6:plotTheme);

        const auto accent=pal.primary;
        if(wallMode)g.fillAll(Colours::black);
        else{g.setColour(pal.panel);g.fillRoundedRectangle(getLocalBounds().toFloat(),5);
        g.setColour(pal.edge.withAlpha(.75f));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),5,1);}
        g.setColour(pal.base);g.fillRect(plot);
        auto r=plot.toFloat().reduced(2);
        if(r.getWidth()<60||r.getHeight()<40)return;
        auto inner=r.reduced(wallMode?2:compact?3:8,wallMode?2:compact?5:10);if(wallMode)inner.removeFromTop(12);else{inner.removeFromLeft(compact?24:30);inner.removeFromBottom(15);}
        if(inner.getWidth()<20||inner.getHeight()<20)return;
        g.setFont(compact?9.f:10.f);
        int m=mode.getSelectedId();
        if(m<=2) {
            float high=jmax(40.f,jmin(20000.f,rate*0.5f));
            auto xFor=[&](float f){return inner.getX()+inner.getWidth()*std::log(f/20.f)/std::log(high/20.f);};
            for(float f:{20.f,100.f,1000.f,10000.f,20000.f}){
                if(f>high)continue;
                float x=xFor(f);
                g.setColour(pal.edge.withAlpha(.35f));g.drawVerticalLine((int)x,inner.getY(),inner.getBottom());
                if(!wallMode){g.setColour(Colours::lightgrey);g.drawText(f>=1000?String((int)(f/1000))+"k":String((int)f),
                    Rectangle<float>(x-14,inner.getBottom()+2,28,12),Justification::centred);}
            }
            if(m==1) {
                for(int db=floorDb;db<=0;db+=(-floorDb/3)){
                    float y=inner.getBottom()-inner.getHeight()*(db-floorDb)/float(-floorDb);
                    g.setColour(pal.edge.withAlpha(.35f));g.drawHorizontalLine((int)y,inner.getX(),inner.getRight());
                    if(!wallMode){g.setColour(Colours::lightgrey);g.drawText(String(db),Rectangle<float>(r.getX(),y-6,32,12),Justification::centredRight);}
                }
                Path path;
                for(int x=0;x<=(int)inner.getWidth();++x){
                    float f=20.f*std::pow(high/20.f,x/inner.getWidth());
                    float y=inner.getBottom()-inner.getHeight()*jlimit(0.f,1.f,(dbAt(f)-floorDb)/float(-floorDb));
                    if(x==0)path.startNewSubPath(inner.getX(),y);else path.lineTo(inner.getX()+x,y);
                }
                if(filledCurve||wallMode){auto area=path;area.lineTo(inner.getRight(),inner.getBottom());area.lineTo(inner.getX(),inner.getBottom());area.closeSubPath();g.setColour(accent.withAlpha(wallMode?.55f:.17f));g.fillPath(area);}
                g.setColour(accent);g.strokePath(path,PathStrokeType(1.6f));
            }else{
                g.drawImage(waterfall,(int)inner.getX(),(int)inner.getY(),(int)inner.getWidth(),(int)inner.getHeight(),0,0,W,H);
                g.setColour(Colours::lightgrey);if(!wallMode)g.drawText("Now",Rectangle<float>(r.getX(),inner.getY(),35,13),Justification::centredRight);
                if(!wallMode)g.drawText("Old",Rectangle<float>(r.getX(),inner.getBottom()-13,35,13),Justification::centredRight);
            }
        } else if(m==3) {
            g.setColour(pal.edge.withAlpha(.45f));
            g.drawHorizontalLine((int)inner.getCentreY(),inner.getX(),inner.getRight());
            g.drawHorizontalLine((int)inner.getY(),inner.getX(),inner.getRight());
            g.drawHorizontalLine((int)inner.getBottom(),inner.getX(),inner.getRight());
            for(int i=0;i<=4;++i)g.drawVerticalLine((int)(inner.getX()+i*inner.getWidth()/4),inner.getY(),inner.getBottom());
            if(wallMode){
                int width=jmax(1,(int)inner.getWidth());
                g.setColour(accent.withAlpha(.85f));
                for(int i=0;i<width;++i){int a=i*N/width,b=jmin(N,jmax(a+1,(i+1)*N/width));float lo=0,hi=0;for(int k=a;k<b;++k){float l=left[(pos+k)%N],r=right[(pos+k)%N];lo=jmin(lo,l,r);hi=jmax(hi,l,r);}float cy=inner.getCentreY(),scale=inner.getHeight()*.48f;g.drawVerticalLine((int)inner.getX()+i,cy-jlimit(-1.f,1.f,hi)*scale,cy-jlimit(-1.f,1.f,lo)*scale);}
            }else for(int ch=0;ch<2;++ch){
                Path path;
                for(int i=0;i<N;++i){
                    auto sample=(ch==0?left:right)[(pos+i)%N];
                    float x=inner.getX()+i*inner.getWidth()/(N-1);
                    float y=inner.getCentreY()-jlimit(-1.f,1.f,sample)*inner.getHeight()*.48f;
                    if(i==0)path.startNewSubPath(x,y);else path.lineTo(x,y);
                }
                g.setColour(ch==0?accent:pal.secondary.withAlpha(.8f));g.strokePath(path,PathStrokeType(1.f));
            }
            g.setColour(Colours::lightgrey);
            if(!wallMode)g.drawText(String(1000.f*N/rate,1)+" ms  /  L + R",inner.removeFromBottom(14),Justification::centredRight);
        }else if(m==4){
            float size=jmin(inner.getWidth(),inner.getHeight());
            auto square=Rectangle<float>(size,size).withCentre(inner.getCentre());
            auto centre=square.getCentre();float radius=size*.48f;
            g.setColour(pal.edge.withAlpha(.6f));g.drawEllipse(square,1);
            g.drawLine(centre.x-radius,centre.y,centre.x+radius,centre.y,1);
            g.drawLine(centre.x,centre.y-radius,centre.x,centre.y+radius,1);
            g.setColour(accent.withAlpha(.65f));
            for(int i=0;i<N;i+=2){
                auto x=left[i],y=right[i];
                float side=jlimit(-1.f,1.f,(x-y)*.5f),mid=jlimit(-1.f,1.f,(x+y)*.5f);
                g.fillRect(centre.x+side*radius,centre.y-mid*radius,1.5f,1.5f);
            }
            g.setColour(Colours::lightgrey);
            if(!wallMode)g.drawText("M",Rectangle<float>(centre.x-8,square.getY(),16,13),Justification::centred);
            if(!wallMode)g.drawText("S",Rectangle<float>(square.getRight()-14,centre.y-7,14,14),Justification::centred);
        }else if(m==5){
            auto meter=inner.reduced(4);float height=meter.getHeight();
            auto meterBar=[&](float db,float x,float ww){
                for(int i=0;i<24;++i){float y=meter.getBottom()-(i+1)*height/24;float threshold=-60.f+(i+1)*60.f/24;
                    g.setColour(accent.withAlpha(db>=threshold?.85f:.12f));g.fillRect(x,y,ww,jmax(1.f,height/24-1));}
            };
            meterBar(peakL,meter.getX(),meter.getWidth()*.22f);
            meterBar(peakR,meter.getX()+meter.getWidth()*.27f,meter.getWidth()*.22f);
            meterBar(rmsL,meter.getX()+meter.getWidth()*.55f,meter.getWidth()*.19f);
            meterBar(rmsR,meter.getX()+meter.getWidth()*.79f,meter.getWidth()*.19f);
            g.setColour(accent);g.setFont(10.f);g.drawFittedText(String(peak,1)+" dBFS",inner.toNearestInt().removeFromTop(13),Justification::centred,1);
        }else{
            auto track=inner.reduced(5);float mid=track.getCentreX();
            g.setColour(accent.withAlpha(.23f));g.drawRect(track,1);
            for(int k=1;k<8;++k)g.drawVerticalLine((int)(track.getX()+k*track.getWidth()/8),track.getY(),track.getBottom());
            float xx=mid+jlimit(-1.f,1.f,correlation)*track.getWidth()*.5f;
            g.setColour(accent.withAlpha(.75f));g.fillRect(jmin(mid,xx),track.getY()+track.getHeight()*.35f,std::abs(xx-mid),track.getHeight()*.3f);
            g.setColour(accent);g.drawVerticalLine((int)xx,track.getY(),track.getBottom());
            g.setFont(12.f);g.drawText(filled?String(correlation,2):String("--"),track.toNearestInt(),Justification::centred);
        }
        g.setColour(wallMode?accent.withAlpha(.65f):pal.edge);g.drawRect(plot,1);
        if(wallMode){g.setColour(accent.withAlpha(.8f));g.setFont(9.f);g.drawFittedText(mode.getText()+" / "+source.getText(),plot.reduced(3).removeFromTop(11),Justification::centredLeft,1);return;}
        g.setColour(Colours::lightgrey);g.setFont(compact?9.f:11.f);
        String stats="Peak "+String(peak,1)+" dBFS  |  RMS "+String(rms,1)+" dBFS";
        if(compact)stats=String(peak,1)+" / "+String(rms,1)+" dBFS";
        if(m==4)stats+="  |  r "+String(correlation,2);
        g.drawFittedText(stats,readout,Justification::centred,1);
        if(filled==0){
            g.setColour(Colours::lightgrey);g.drawText("Waiting for audio",plot,Justification::centred);
        }
    }
private:
    void reset(){
        left.fill(0);right.fill(0);spectrum.fill(-120);pos=filled=0;peak=rms=peakL=peakR=rmsL=rmsR=-90;correlation=0;
        waterfall.clear(waterfall.getBounds(),juce::Colours::black);repaint();
    }
    float dbAt(float f)const{
        float index=juce::jlimit(0.f,float(N/2-2),f*N/rate);
        int i=(int)index;float a=index-i;return spectrum[i]*(1-a)+spectrum[i+1]*a;
    }
    void transform(std::array<std::complex<float>,N>& data){
        for(int i=1,j=0;i<N;++i){int bit=N>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(data[i],data[j]);}
        for(int len=2;len<=N;len*=2){
            float angle=-2.f*juce::MathConstants<float>::pi/len;
            std::complex<float> step(std::cos(angle),std::sin(angle));
            for(int i=0;i<N;i+=len){
                std::complex<float> w(1,0);
                for(int j=0;j<len/2;++j){auto u=data[i+j],v=data[i+j+len/2]*w;data[i+j]=u+v;data[i+j+len/2]=u-v;w*=step;}
            }
        }
    }
    void timerCallback() override {
        using namespace juce;
        if(freeze.getToggleState())return;
        int got=Tap::instance(slot).drain(token,[this](const Tap::Frame& f){
            if(rate!=f.rate){rate=f.rate;filled=0;pos=0;left.fill(0);right.fill(0);}
            left[pos]=f.l;right[pos]=f.r;pos=(pos+1)%N;filled=jmin(N,filled+1);
        });
        if(got==0){if(++emptyTicks==juce::jmax(2,refresh/3))reset();return;}emptyTicks=0;
        if(filled<N){repaint();return;}
        double ll=0,rr=0,lr=0;float pk=0,pl=0,pr=0;
        for(int i=0;i<N;++i){
            int j=(pos+i)%N;float x=left[j],y=right[j];
            fftL[i]={x*window[i],0};fftR[i]={y*window[i],0};
            ll+=double(x)*x;rr+=double(y)*y;lr+=double(x)*y;pk=jmax(pk,std::abs(x),std::abs(y));pl=jmax(pl,std::abs(x));pr=jmax(pr,std::abs(y));
        }
        peak=Decibels::gainToDecibels(pk,-90.f);
        peakL=Decibels::gainToDecibels(pl,-90.f);peakR=Decibels::gainToDecibels(pr,-90.f);
        rmsL=Decibels::gainToDecibels((float)std::sqrt(ll/N),-90.f);rmsR=Decibels::gainToDecibels((float)std::sqrt(rr/N),-90.f);
        rms=Decibels::gainToDecibels((float)std::sqrt((ll+rr)/(2*N)),-90.f);
        correlation=(ll*rr>1e-16)?(float)(lr/std::sqrt(ll*rr)):0;
        if(mode.getSelectedId()<=2){
            transform(fftL);transform(fftR);
            for(int i=0;i<N/2;++i){
                float magnitude=std::max(std::abs(fftL[i]),std::abs(fftR[i]))*4.f/N;
                float db=Decibels::gainToDecibels(magnitude,-120.f);
                spectrum[i]=jmax(db,spectrum[i]-60.f/refresh);
            }
            if(mode.getSelectedId()==2){
                waterfall.moveImageSection(0,1,0,0,W,H-1);
                for(int x=0;x<W;++x){
                    float f=20.f*std::pow(jmin(20000.f,rate*.5f)/20.f,float(x)/(W-1));
                    float v=jlimit(0.f,1.f,(dbAt(f)-floorDb)/float(-floorDb));
                    auto pal=instrumentPalette(wallMode?6:plotTheme);
                    auto c=wallMode?pal.base.interpolatedWith(pal.primary,std::pow(v,1.5f)):(v<.65f?pal.base.interpolatedWith(pal.primary,v/.65f):pal.primary.interpolatedWith(Colour(0xffffe9aa),(v-.65f)/.35f));
                    waterfall.setPixelAt(x,0,c);
                }
            }
        }
        repaint();
    }
    juce::Label title;
    juce::ComboBox source,mode;
    juce::TextButton freeze,clear;
    juce::Rectangle<int> plot,readout;
    juce::Image waterfall;
    std::array<float,N> left{},right{},window{};
    std::array<float,N/2> spectrum{};
    std::array<std::complex<float>,N> fftL{},fftR{};
    uint32_t token=0;
    int slot=0,plotTheme=1,refresh=25,floorDb=-90;
    bool active=false,filledCurve=true,compact=false,wallMode=false;int wallIndex=0;
    int pos=0,filled=0,emptyTicks=0;
    float rate=48000,peak=-90,rms=-90,correlation=0,peakL=-90,peakR=-90,rmsL=-90,rmsR=-90;
};
}
#endif
