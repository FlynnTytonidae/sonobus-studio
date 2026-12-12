// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioVisualizer.h"
#include "SonobusPluginProcessor.h"
#if JUCE_ANDROID
#include <deque>
#include <limits>
namespace StudioVisualizer {
class NetworkPanel final : public juce::Component, private juce::Timer {
    using String=juce::String;
    struct Sample {
        double t=0;
        std::array<float,9> v{};
        bool valid=false;
    };
    struct Peer {String name,key;int index=0;};
public:
    explicit NetworkPanel(SonobusAudioProcessor& p):processor(p) {
        using namespace juce;
        title.setText("NETWORK / LATENCY",dontSendNotification);title.setFont(13.f);
        addAndMakeVisible(title);addAndMakeVisible(peer);addAndMakeVisible(metric);
        addAndMakeVisible(window);addAndMakeVisible(interval);
        const char* names[]={"Audio RTT","Network ping","Incoming audio","Outgoing audio","Jitter estimate","Receive buffer","Dropped / sec","Receive kbps","Send kbps"};
        for(int i=0;i<9;++i)metric.addItem(names[i],i+1);
        metric.setSelectedId(1,dontSendNotification);
        window.addItem("15 sec",1);window.addItem("60 sec",2);window.addItem("120 sec",3);window.setSelectedId(2,dontSendNotification);
        interval.addItem("250 ms",1);interval.addItem("500 ms",2);interval.addItem("1 second",3);interval.setSelectedId(2,dontSendNotification);
        freeze.setButtonText("Freeze");freeze.setClickingTogglesState(true);addAndMakeVisible(freeze);
        clear.setButtonText("Clear");addAndMakeVisible(clear);
        metric.onChange=[this]{repaint();};window.onChange=[this]{repaint();};
        interval.onChange=[this]{if(active)startTimer(period());};
        peer.onChange=[this]{int i=peer.getSelectedId()-1;if(i>=0&&i<(int)peers.size())selected=peers[i].key;reset();};
        clear.onClick=[this]{reset();};
        freeze.onClick=[this]{baseline=false;};
    }
    ~NetworkPanel()override{stopTimer();}
    void setActive(bool b){if(active==b)return;active=b;baseline=false;if(b){refreshPeers();startTimer(period());}else stopTimer();}
    void setTheme(int t){theme=t;repaint();}
    void setWall(bool b){wallMode=b;setCompact(b);title.setVisible(!b);resized();repaint();}
    void setCompact(bool b){
        if(compact==b)return;compact=b;
        for(auto* x:std::initializer_list<juce::Component*>{&peer,&metric,&window,&interval,&freeze,&clear})x->setVisible(!b);
        resized();repaint();
    }
    void resized()override{
        auto r=getLocalBounds().reduced(7);
        if(wallMode){plot=getLocalBounds().reduced(2);summary={};return;}
        title.setBounds(r.removeFromTop(22));
        if(compact){summary=r.removeFromBottom(35);plot=r.reduced(2);return;}
        auto line=r.removeFromTop(32);peer.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));metric.setBounds(line.reduced(2));
        line=r.removeFromTop(30);window.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));interval.setBounds(line.reduced(2));
        line=r.removeFromBottom(30);freeze.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));clear.setBounds(line.reduced(2));
        summary=r.removeFromBottom(75);plot=r.reduced(2);
    }
    void paintWall(juce::Graphics& g){
        using namespace juce;
        const auto pal=Panel::instrumentPalette(6);g.fillAll(Colours::black);
        const int metrics[]={0,1,2,3,4,5,6,7,8};
        const char* labels[]={"RTT","PING","IN","OUT","JITTER~","BUFFER","DROPS/s","RX kbps","TX kbps"};
        auto b=getLocalBounds();int cols=b.getWidth()>=210?3:2,rows=(9+cols-1)/cols;
        int seconds=window.getSelectedId()==1?15:window.getSelectedId()==3?120:60;
        double now=history.empty()?Time::getMillisecondCounterHiRes()/1000.0:history.back().t;
        for(int k=0;k<9;++k){
            int m=metrics[k],x=k%cols,y=k/cols;
            Rectangle<int> tile(x*b.getWidth()/cols,y*b.getHeight()/rows,(x+1)*b.getWidth()/cols-x*b.getWidth()/cols,(y+1)*b.getHeight()/rows-y*b.getHeight()/rows);
            tile=tile.reduced(1);g.setColour(pal.primary.withAlpha(.55f));g.drawRect(tile,1);
            auto head=tile.reduced(3).removeFromTop(12);g.setColour(pal.primary);g.setFont(9.f);
            String value="--";
            if(!history.empty()&&history.back().valid&&history.back().v[m]>=0)value=String(history.back().v[m],m==6?1:0);
            if(m<=5&&value!="--")value+=" ms";
            g.drawFittedText(String(labels[k])+" "+value,head,Justification::centredLeft,1);
            auto r=tile.toFloat().reduced(3);r.removeFromTop(13);if(r.getHeight()<4||r.getWidth()<4)continue;
            float axis=m>=7?64.f:m==6?1.f:10.f;
            for(auto& s:history)if(s.valid&&s.t>=now-seconds&&std::isfinite(s.v[m]))axis=jmax(axis,s.v[m]*1.2f);
            for(int z=1;z<4;++z){g.setColour(pal.primary.withAlpha(.12f));g.drawHorizontalLine((int)(r.getY()+z*r.getHeight()/4),r.getX(),r.getRight());g.drawVerticalLine((int)(r.getX()+z*r.getWidth()/4),r.getY(),r.getBottom());}
            Path trace;bool started=false;for(auto& s:history){if(s.t<now-seconds)continue;if(!s.valid||!std::isfinite(s.v[m])||s.v[m]<0){started=false;continue;}float xx=r.getRight()-float((now-s.t)/seconds)*r.getWidth(),yy=r.getBottom()-jlimit(0.f,1.f,s.v[m]/axis)*r.getHeight();if(started)trace.lineTo(xx,yy);else{trace.startNewSubPath(xx,yy);started=true;}}
            g.setColour(pal.primary);g.strokePath(trace,PathStrokeType(1.f));
        }
    }
    void paint(juce::Graphics& g)override{
        using namespace juce;
        if(wallMode){paintWall(g);return;}
        auto pal=Panel::instrumentPalette(theme);
        g.setColour(pal.panel);g.fillRoundedRectangle(getLocalBounds().toFloat(),5);
        g.setColour(pal.edge);g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),5,1);
        g.setColour(pal.base);g.fillRect(plot);
        auto r=plot.toFloat().reduced(5);if(!wallMode){r.removeFromLeft(34);r.removeFromBottom(14);}
        if(r.getWidth()<12||r.getHeight()<12)return;
        int m=jlimit(0,8,metric.getSelectedId()-1);
        int secs=window.getSelectedId()==1?15:window.getSelectedId()==3?120:60;
        double now=history.empty()?Time::getMillisecondCounterHiRes()/1000.0:history.back().t;
        float lo=std::numeric_limits<float>::infinity(),hi=0,total=0;int count=0;
        for(auto& x:history)if(x.t>=now-secs && x.valid && std::isfinite(x.v[m]) && x.v[m]>=0){
            lo=jmin(lo,x.v[m]);hi=jmax(hi,x.v[m]);total+=x.v[m];++count;
        }
        float axis=jmax(m>=7?64.f:m==6?1.f:10.f,hi*1.2f);
        g.setFont(10.f);
        for(int i=0;i<=4;++i){
            float y=r.getBottom()-i*r.getHeight()/4;
            g.setColour(pal.edge.withAlpha(.35f));g.drawHorizontalLine((int)y,r.getX(),r.getRight());
            if(!wallMode){g.setColour(Colours::lightgrey);g.drawText(String(axis*i/4,axis<10?1:0),Rectangle<float>(plot.getX(),y-6,33,12),Justification::centredRight);}
        }
        for(int i=0;i<=3;++i){
            float x=r.getX()+i*r.getWidth()/3;
            g.setColour(pal.edge.withAlpha(.35f));g.drawVerticalLine((int)x,r.getY(),r.getBottom());
        }
        if(!wallMode){g.setColour(Colours::lightgrey);g.drawText("-"+String(secs)+"s",Rectangle<float>(r.getX(),r.getBottom(),45,14),Justification::centredLeft);
        g.drawText("now",Rectangle<float>(r.getRight()-35,r.getBottom(),35,14),Justification::centredRight);}
        Path path;bool started=false;
        for(auto& x:history){
            if(x.t<now-secs)continue;
            if(!x.valid||!std::isfinite(x.v[m])||x.v[m]<0){started=false;continue;}
            float xx=r.getRight()-float((now-x.t)/secs)*r.getWidth(),yy=r.getBottom()-jlimit(0.f,1.f,x.v[m]/axis)*r.getHeight();
            if(!started){path.startNewSubPath(xx,yy);started=true;}else path.lineTo(xx,yy);
        }
        g.setColour(pal.primary);g.strokePath(path,PathStrokeType(1.7f));
        if(!count){g.setColour(Colours::lightgrey);g.drawFittedText("No peer data yet",plot,Justification::centred,1);}
        if(wallMode){g.setColour(pal.primary);g.drawRect(plot,1);g.setFont(10.f);g.drawText(metric.getText(),plot.reduced(5).removeFromTop(14),Justification::centredLeft);return;}
        auto s=summary;
        g.setColour(Colours::lightgrey);g.setFont(11.f);
        const String unit=m>=7?" kbps":m==6?" /s":" ms";
        auto fmt=[&](float n){return n>=0 && std::isfinite(n)?String(n,1):String("--");};
        String stats=count?"Min "+fmt(lo)+"  Avg "+fmt(total/count)+"  Max "+fmt(hi)+unit:"Min --  Avg --  Max --";
        g.drawFittedText(stats,s.removeFromTop(17),Justification::centred,1);
        if(history.empty()||!history.back().valid)return;
        auto v=history.back().v;
        g.drawFittedText("Ping "+fmt(v[1])+"  |  Audio RTT "+fmt(v[0])+" ms",s.removeFromTop(16),Justification::centred,1);
        if(compact)return;
        g.drawFittedText("In "+fmt(v[2])+"  Out "+fmt(v[3])+"  Jitter ~"+fmt(v[4])+"  Buf "+fmt(v[5])+" ms",s.removeFromTop(16),Justification::centred,1);
        g.drawFittedText("Rx "+fmt(v[7])+"  Tx "+fmt(v[8])+" kbps  |  Drops "+fmt(v[6])+"/s",s.removeFromTop(16),Justification::centred,1);
        g.setColour(pal.primary);g.drawFittedText(status,s,Justification::centred,1);
    }
private:
    int period()const{return interval.getSelectedId()==1?250:interval.getSelectedId()==3?1000:500;}
    void reset(){history.clear();baseline=false;status.clear();repaint();}
    void refreshPeers(){
        using namespace juce;
        std::vector<Peer> next;
        for(int i=0,n=processor.getNumberRemotePeers();i<n;++i){
            if(!processor.getRemotePeerConnected(i))continue;
            String host;int port=0;
            if(!processor.getRemotePeerAddressInfo(i,host,port))continue;
            auto name=processor.getRemotePeerUserName(i);
            if(name.isEmpty())name=host+":"+String(port);
            next.push_back({name,name+"|"+host+":"+String(port),i});
        }
        bool changed=next.size()!=peers.size();
        if(!changed)for(size_t i=0;i<next.size();++i)if(next[i].key!=peers[i].key){changed=true;break;}
        peers=std::move(next);
        if(!changed)return;
        peer.clear(dontSendNotification);
        int wanted=-1;
        for(size_t i=0;i<peers.size();++i){peer.addItem(peers[i].name,(int)i+1);if(peers[i].key==selected)wanted=(int)i;}
        if(wanted<0){selected=peers.empty()?String():peers[0].key;wanted=peers.empty()?-1:0;reset();}
        peer.setSelectedId(wanted+1,dontSendNotification);
        peer.setTextWhenNothingSelected("No connected peers");
    }
    void timerCallback()override{
        using namespace juce;
        if(freeze.getToggleState())return;
        refreshPeers();int index=-1;
        for(auto& p:peers)if(p.key==selected){index=p.index;break;}
        if(compact)title.setText("NETWORK / "+metric.getText()+(index<0?"":" / "+peer.getText()),dontSendNotification);
        else title.setText("NETWORK / LATENCY",dontSendNotification);
        if(index<0){if(!history.empty())reset();return;}
        SonobusAudioProcessor::LatencyInfo lat;
        if(!processor.getRemotePeerLatencyInfo(index,lat))return;
        auto now=Time::getMillisecondCounterHiRes()/1000.0;
        auto rx=processor.getRemotePeerBytesReceived(index),tx=processor.getRemotePeerBytesSent(index),drop=processor.getRemotePeerPacketsDropped(index);
        auto dt=now-lastTime;
        Sample s;s.t=now;s.valid=true;s.v.fill(-1);
        s.v[1]=lat.pingMs;s.v[4]=lat.jitterMs;s.v[5]=processor.getRemotePeerBufferTime(index);
        if(!lat.legacy||lat.isreal){s.v[0]=lat.totalRoundtripMs;s.v[2]=lat.incomingMs;s.v[3]=lat.outgoingMs;}
        if(baseline&&dt>0&&dt<5){
            if(drop>=lastDrop)s.v[6]=float((drop-lastDrop)/dt);
            if(rx>=lastRx)s.v[7]=float((rx-lastRx)*8.0/(1000.0*dt));
            if(tx>=lastTx)s.v[8]=float((tx-lastTx)*8.0/(1000.0*dt));
        }
        lastRx=rx;lastTx=tx;lastDrop=drop;lastTime=now;baseline=true;
        status=lat.legacy?(lat.isreal?(lat.estimated?"Legacy / estimated":"Legacy RTT test"):"Legacy / audio RTT unavailable"):"Audio delays calculated; jitter estimated";
        history.push_back(s);
        while(!history.empty()&&(history.size()>600||history.front().t<now-125))history.pop_front();
        repaint();
    }
    SonobusAudioProcessor& processor;
    juce::Label title;juce::ComboBox peer,metric,window,interval;juce::TextButton freeze,clear;
    juce::Rectangle<int> plot,summary;
    std::vector<Peer> peers;std::deque<Sample> history;String selected,status;
    bool active=false,baseline=false,compact=false,wallMode=false;int theme=1;
    int64_t lastRx=0,lastTx=0,lastDrop=0;double lastTime=0;
};

class Workspace final : public juce::Component {
public:
    explicit Workspace(SonobusAudioProcessor& p):network(p) {
        using namespace juce;
        heading.setText("STUDIO  /  ANALYSIS",dontSendNotification);heading.setFont(18.f);addAndMakeVisible(heading);
        close.setButtonText("Mixer");close.onClick=[this]{if(onClose)onClose();};addAndMakeVisible(close);
        options.setButtonText("Options");options.setClickingTogglesState(true);options.onClick=[this]{resized();};addAndMakeVisible(options);
        focus.setButtonText("Focus");focus.setClickingTogglesState(true);focus.onClick=[this]{resized();view.setViewPosition(0,0);};addAndMakeVisible(focus);
        const char* layouts[]={"Audio monitor","Network monitor","Dashboard: 2 + network","Dashboard: 4 + network","Dashboard: 4 audio"};
        for(int i=0;i<5;++i)layout.addItem(layouts[i],i+1);
        layout.setSelectedId(1,dontSendNotification);addAndMakeVisible(layout);
        const char* themes[]={"App theme","CRT green","Amber scope","Digital blue","Monochrome"};
        for(int i=0;i<5;++i)theme.addItem(themes[i],i+1);
        theme.setSelectedId(1,dontSendNotification);addChildComponent(theme);
        speed.addItem("10 FPS",1);speed.addItem("25 FPS",2);speed.addItem("40 FPS",3);speed.setSelectedId(2,dontSendNotification);addChildComponent(speed);
        range.addItem("-60 dB",1);range.addItem("-90 dB",2);range.addItem("-120 dB",3);range.setSelectedId(2,dontSendNotification);addChildComponent(range);
        fill.setButtonText("Fill FFT");fill.setToggleState(true,dontSendNotification);addChildComponent(fill);
        auto configure=[this]{applyOptions();saveOptions();};
        theme.onChange=configure;speed.onChange=configure;range.onChange=configure;fill.onClick=configure;
        view.setViewedComponent(&canvas,false);view.setScrollBarsShown(true,false);addAndMakeVisible(view);
        for(int i=0;i<6;++i){panels[i]=std::make_unique<Panel>(i,i+1);canvas.addChildComponent(panels[i].get());}
        canvas.addChildComponent(network);
        wall.setButtonText("Wall");wall.setClickingTogglesState(true);wall.onClick=[this]{if(onImmersive)onImmersive(wall.getToggleState());updatePanels();resized();view.setViewPosition(0,0);};addAndMakeVisible(wall);
        layout.onChange=[this]{updatePanels();view.setViewPosition(0,0);resized();saveOptions();};
        loadOptions();
        applyOptions();updatePanels();
        setOpaque(true);setWantsKeyboardFocus(true);
    }
    ~Workspace()override{destroying=true;if(wall.getToggleState()&&onImmersive)onImmersive(false);for(auto& x:panels)if(x)x->setActive(false);network.setActive(false);view.setViewedComponent(nullptr,false);}
    std::function<void()> onClose;
    std::function<void(bool)> onImmersive;
    std::function<int(int)> safeInset;
    void back(){if(wall.getToggleState()){wall.setToggleState(false,juce::dontSendNotification);if(onImmersive)onImmersive(false);updatePanels();resized();}else if(focus.getToggleState()){focus.setToggleState(false,juce::dontSendNotification);resized();}else if(onClose)onClose();}
    void visibilityChanged()override{if(!isVisible()&&wall.getToggleState()){wall.setToggleState(false,juce::dontSendNotification);if(onImmersive)onImmersive(false);}updatePanels();}
    void parentHierarchyChanged()override{updatePanels();}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::escapeKey){back();return true;}return false;
    }
    void paint(juce::Graphics& g)override{
        auto pal=Panel::instrumentPalette(theme.getSelectedId());
        g.fillAll(wall.getToggleState()?juce::Colours::black:pal.base);
    }
    void resized()override{
        using namespace juce;
        auto r=getLocalBounds().reduced(wall.getToggleState()?1:6);
        bool dense=wall.getToggleState();
        if(dense){
            auto inset=[this](int edge,int fallback){return juce::jmax(fallback,safeInset?safeInset(edge):0);};
            r.removeFromTop(inset(0,34));r.removeFromLeft(inset(1,8));r.removeFromRight(inset(2,8));r.removeFromBottom(inset(3,12));
            heading.setVisible(false);close.setVisible(false);focus.setVisible(false);options.setVisible(false);layout.setVisible(false);
            for(auto* x:std::initializer_list<Component*>{&theme,&speed,&range,&fill})x->setVisible(false);
            auto bar=r.removeFromTop(23);wall.setButtonText("X");wall.setBounds(bar.removeFromRight(27));
            auto accent=StudioAppearance::accent(StudioAppearance::active());wall.setColour(TextButton::buttonColourId,Colours::black);wall.setColour(TextButton::buttonOnColourId,Colours::black);wall.setColour(TextButton::textColourOnId,accent);wall.setColour(TextButton::textColourOffId,accent);
            view.setBounds(r);view.setScrollBarsShown(false,false);
            int ww=r.getWidth(),hh=r.getHeight(),count=audioCount();bool net=hasNetwork();
            canvas.setSize(ww,hh);
            for(int i=0;i<6;++i)if(panels[i])panels[i]->setWall(true,i);
            network.setWall(true);
            if(count==0)network.setBounds(0,0,ww,hh);
            else if(count==1)panels[0]->setBounds(0,0,ww,hh);
            else {
                bool landscape=ww>hh;
                int aw=landscape&&net?ww*3/5:ww,ah=!landscape&&net?hh*3/5:hh;
                int cols=landscape?3:2,rows=(count+cols-1)/cols;
                for(int i=0;i<count;++i){
                    int x=i%cols,y=i/cols;
                    panels[i]->setBounds(Rectangle<int>(x*aw/cols,y*ah/rows,(x+1)*aw/cols-x*aw/cols,(y+1)*ah/rows-y*ah/rows).reduced(1));
                }
                if(net)network.setBounds(landscape?Rectangle<int>(aw,0,ww-aw,hh):Rectangle<int>(0,ah,ww,hh-ah));
            }
            wall.toFront(false);return;
        }
        heading.setVisible(true);close.setVisible(true);focus.setVisible(true);wall.setVisible(true);
        wall.setButtonText("Wall");wall.removeColour(TextButton::buttonColourId);wall.removeColour(TextButton::buttonOnColourId);wall.removeColour(TextButton::textColourOnId);wall.removeColour(TextButton::textColourOffId);view.setScrollBarsShown(true,false);
        for(int i=0;i<6;++i)if(panels[i])panels[i]->setWall(false,i);network.setWall(false);
        auto top=r.removeFromTop(36);
        close.setBounds(top.removeFromRight(58).reduced(2));
        focus.setBounds(top.removeFromRight(49).reduced(2));
        wall.setBounds(top.removeFromRight(43).reduced(2));
        heading.setBounds(top.reduced(3));
        bool normal=!focus.getToggleState();
        focus.setButtonText(normal?"Focus":"Edit");
        for(auto& panel:panels)if(panel)panel->setCompact(!normal);
        network.setCompact(!normal);
        layout.setVisible(normal);options.setVisible(normal);
        if(normal){
            auto row=r.removeFromTop(34);
            options.setBounds(row.removeFromRight(74).reduced(2));layout.setBounds(row.reduced(2));
        }
        bool show=normal&&options.getToggleState();
        for(auto* x:std::initializer_list<Component*>{&theme,&speed,&range,&fill})x->setVisible(show);
        if(show){
            auto row=r.removeFromTop(34);theme.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));speed.setBounds(row.reduced(2));
            row=r.removeFromTop(32);range.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2));fill.setBounds(row.reduced(2));
        }
        view.setBounds(r);
        int type=layout.getSelectedId(),count=audioCount(),w=jmax(100,view.getWidth()-view.getScrollBarThickness());
        bool net=hasNetwork();
        int cols=((w>=600||(!normal&&count==4&&w>=300))&&count>=2)?2:1;
        int rows=(count+cols-1)/cols;
        int audioMin=normal?(cols==2?240:235):105,netMin=normal?290:120;
        int available=view.getHeight();
        // In landscape focus mode put latency beside the instruments.
        if(!normal && net && count>0 && w>=600 && available>=230){
            int aw=w*2/3,nw=w-aw;
            int cc=count==4?2:1,rr=(count+cc-1)/cc;
            canvas.setSize(w,available);
            for(int i=0;i<count;++i)panels[i]->setBounds(Rectangle<int>(i%cc*aw/cc,i/cc*available/rr,aw/cc,available/rr).reduced(3));
            network.setBounds(Rectangle<int>(aw,0,nw,available).reduced(3));return;
        }
        int totalMin=rows*audioMin+(net?netMin:0);
        int extra=jmax(0,available-totalMin);
        int audioH=rows?audioMin+extra/(rows+(net?1:0)):0;
        int networkH=net?jmax(netMin,available-rows*audioH):0;
        if(type==1)audioH=jmax(audioMin,available);
        canvas.setSize(w,rows*audioH+networkH);
        for(int i=0;i<count;++i){
            int col=i%cols,row=i/cols;
            panels[i]->setBounds(juce::Rectangle<int>(col*w/cols,row*audioH,w/cols,audioH).reduced(3));
        }
        if(net)network.setBounds(juce::Rectangle<int>(0,rows*audioH,w,networkH).reduced(3));
    }
private:
    juce::File optionsFile()const{return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("sonobus-studio-analysis-v1.txt");}
    void loadOptions(){
        auto f=optionsFile();if(!f.existsAsFile())return;
        auto a=juce::StringArray::fromLines(f.loadFileAsString());if(a.size()<5)return;
        layout.setSelectedId(juce::jlimit(1,5,a[0].getIntValue()),juce::dontSendNotification);
        theme.setSelectedId(juce::jlimit(1,5,a[1].getIntValue()),juce::dontSendNotification);
        speed.setSelectedId(juce::jlimit(1,3,a[2].getIntValue()),juce::dontSendNotification);
        range.setSelectedId(juce::jlimit(1,3,a[3].getIntValue()),juce::dontSendNotification);
        fill.setToggleState(a[4].getIntValue()!=0,juce::dontSendNotification);
    }
    void saveOptions(){
        using juce::String;
        optionsFile().replaceWithText(String(layout.getSelectedId())+"\n"+String(theme.getSelectedId())+"\n"+String(speed.getSelectedId())+"\n"+String(range.getSelectedId())+"\n"+String(fill.getToggleState()?1:0));
    }
    int audioCount()const{int t=layout.getSelectedId();return t==1?1:t==2?0:wall.getToggleState()?6:t==3?2:4;}
    bool hasNetwork()const{int t=layout.getSelectedId();return t==2||t==3||t==4;}
    void updatePanels(){
        if(destroying||!panels[0])return;
        for(int i=0;i<6;++i)if(panels[i]){bool show=i<audioCount();panels[i]->setVisible(show);panels[i]->setActive(isShowing()&&show);}
        network.setVisible(hasNetwork());network.setActive(isShowing()&&hasNetwork());
        view.setVisible(true);
    }
    void applyOptions(){
        int hz=speed.getSelectedId()==1?10:speed.getSelectedId()==3?40:25;
        int db=range.getSelectedId()==1?-60:range.getSelectedId()==3?-120:-90;
        for(auto& p:panels)if(p)p->configure(theme.getSelectedId(),hz,db,fill.getToggleState());
        network.setTheme(theme.getSelectedId());repaint();
    }
    bool destroying=false;
    juce::Label heading;
    juce::TextButton close,options,focus,wall;juce::ComboBox layout,theme,speed,range;juce::ToggleButton fill;
    juce::Component canvas;juce::Viewport view;
    std::array<std::unique_ptr<Panel>,6> panels;
    NetworkPanel network;
};
}
#endif
