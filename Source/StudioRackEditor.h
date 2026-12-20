// SPDX-License-Identifier: GPLv3-or-later
#pragma once
#include "StudioRack.h"
#include "StudioEQEditor.h"
#include "StudioDelayEditor.h"
#include "StudioReverbEditor.h"
#include "StudioModulationEditor.h"
#include "StudioPitchEditor.h"
#if JUCE_ANDROID
namespace StudioRack {
class Panel final:public Component,private Timer {
    class Slot final:public Component {
    public:
        Slot(Panel& rack,int effect):owner(rack),id(effect){
            edit.setButtonText("Edit");edit.onClick=[this]{owner.open(id);};addAndMakeVisible(edit);
            power.setButtonText("On");power.onClick=[this]{owner.toggle(id,power.getToggleState());};addAndMakeVisible(power);
            up.setButtonText("^");down.setButtonText("v");up.setTooltip("Move effect earlier");down.setTooltip("Move effect later");
            up.onClick=[this]{owner.move(id,-1);};down.onClick=[this]{owner.move(id,1);};addAndMakeVisible(up);addAndMakeVisible(down);
        }
        void update(bool enabled,bool available,int index,int mode){
            on=enabled;position=index;modMode=mode;power.setToggleState(on,dontSendNotification);
            power.setEnabled(available);edit.setEnabled(available);up.setEnabled(available&&index>0);down.setEnabled(available&&index<Count-1);repaint();
        }
        void resized()override{
            auto r=getLocalBounds().reduced(5);auto right=r.removeFromRight(102);
            edit.setBounds(right.removeFromRight(49).reduced(1));power.setBounds(right.reduced(1));
            auto m=r.removeFromRight(26);up.setBounds(m.removeFromTop(m.getHeight()/2).reduced(1));down.setBounds(m.reduced(1));
        }
        void paint(Graphics& g)override{
            auto pal=StudioAppearance::palette(StudioAppearance::active().theme);auto a=StudioAppearance::accent(StudioAppearance::active());
            auto r=getLocalBounds().toFloat().reduced(.5f);g.setColour(pal.panel);g.fillRoundedRectangle(r,5);g.setColour((on?a:pal.edge).withAlpha(on?.85f:.5f));g.drawRoundedRectangle(r,5,1);
            g.setColour(a.withAlpha(.8f));for(int yy=-6;yy<=6;yy+=6)for(int xx=0;xx<2;++xx)g.fillEllipse(9.f+6*xx,r.getCentreY()+yy-1.5f,3,3);
            auto b=getLocalBounds().reduced(5);b.removeFromLeft(25);b.removeFromRight(128);
            const char* names[]={"Parametric EQ","Modulation","Stereo Delay","Studio Reverb","Pitch Correction"};
            String sub=id==EQ?"7 bands":id==Modulation?(modMode==0?"Chorus":modMode==1?"Flanger":"Phaser"):id==Delay?"Tempo / stereo":id==Pitch?"Voice / Auto tune":"Stereo space";
            g.setColour(on?a:pal.edge.brighter(.5f));g.setFont(13.f);g.drawFittedText(String(position+1)+". "+names[id],b.removeFromTop(b.getHeight()/2),Justification::centredLeft,1,.7f);
            g.setColour(Colours::lightgrey.withAlpha(.7f));g.setFont(11.f);g.drawFittedText(sub+(on?"":" / Bypassed"),b,Justification::centredLeft,1,.7f);
        }
        void mouseDown(const MouseEvent& ev)override{if(ev.position.x<27&&owner.available){dragging=true;owner.beginDrag(id);}}
        void mouseDrag(const MouseEvent& ev)override{if(dragging)owner.drag(ev.getEventRelativeTo(&owner.rackContent).position.y);}
        void mouseUp(const MouseEvent&)override{if(dragging){dragging=false;owner.endDrag();}}
    private:
        Panel& owner;int id,position=0,modMode=0;bool on=false,dragging=false;TextButton edit,up,down;ToggleButton power;
    };
public:
    Panel(SonobusAudioProcessor& proc,int t,uint64_t id,const String& key):p(proc),target(t),peerId(id),peerKey(key){
        heading.setFont(15.f);addAndMakeVisible(heading);
        close.setButtonText("Close");close.onClick=[this]{if(detail)returnToRack();else if(auto* box=findParentComponentOfClass<CallOutBox>())box->dismiss();};addAndMakeVisible(close);
        reset.setButtonText("Reset order");reset.onClick=[this]{if(available){p.setStudioRackOrder(target,peerId,defaultOrder(target));refresh();}};rackContent.addAndMakeVisible(reset);
        note.setFont(11.f);note.setJustificationType(Justification::centred);rackContent.addAndMakeVisible(note);
        presetName.setTextToShowWhenEmpty("Name new chain",Colours::grey);presetName.setMultiLine(false);rackContent.addAndMakeVisible(presetName);
        saveButton.setButtonText("Save");saveButton.onClick=[this]{saveChain();};rackContent.addAndMakeVisible(saveButton);
        presetChoice.setTextWhenNothingSelected("Saved chains");rackContent.addAndMakeVisible(presetChoice);
        loadButton.setButtonText("Load");loadButton.onClick=[this]{loadChain();};rackContent.addAndMakeVisible(loadButton);
        for(int i=0;i<Count;++i){slots[i]=std::make_unique<Slot>(*this,i);rackContent.addAndMakeVisible(*slots[i]);}
        rackView.setViewedComponent(&rackContent,false);rackView.setScrollBarsShown(true,false);rackView.setScrollOnDragMode(Viewport::ScrollOnDragMode::never);addAndMakeVisible(rackView);
        addChildComponent(detailView);detailView.setScrollBarsShown(true,false);detailView.setScrollOnDragMode(Viewport::ScrollOnDragMode::never);refreshPresets();refresh();startTimerHz(3);
    }
    ~Panel()override{stopTimer();detailView.setViewedComponent(nullptr,false);detail.reset();rackView.setViewedComponent(nullptr,false);}
    void resized()override{
        auto r=getLocalBounds().reduced(8);auto top=r.removeFromTop(34);close.setBounds(top.removeFromRight(65).reduced(1));heading.setBounds(top);
        if(detail){detailView.setBounds(r);detail->setSize(jmax(140,r.getWidth()-detailView.getScrollBarThickness()),jmax(500,r.getHeight()));return;}
        rackView.setBounds(r);rackContent.setSize(jmax(140,r.getWidth()-rackView.getScrollBarThickness()),jmax(448,r.getHeight()));
        r=rackContent.getLocalBounds().reduced(2);
        auto line=r.removeFromBottom(34);saveButton.setBounds(line.removeFromRight(65).reduced(1));presetName.setBounds(line.reduced(1));
        line=r.removeFromBottom(34);loadButton.setBounds(line.removeFromRight(65).reduced(1));presetChoice.setBounds(line.reduced(1));
        reset.setBounds(r.removeFromBottom(30).removeFromRight(112).reduced(1));note.setBounds(r.removeFromBottom(28));
        rowsArea=r.reduced(0,2);for(int i=0;i<Count;++i)slots[state.order[i]]->setBounds(row(i).reduced(1,2));
    }
    void paint(Graphics& g)override{
        auto pal=StudioAppearance::palette(StudioAppearance::active().theme);g.fillAll(pal.base.interpolatedWith(pal.panel,.3f));
    }
    void paintOverChildren(Graphics& g)override{
        if(dragFrom<0||dragTo<0||dragFrom==dragTo||detail)return;
        auto a=StudioAppearance::accent(StudioAppearance::active());int y=dragTo<dragFrom?row(dragTo).getY():row(dragTo).getBottom();
        auto left=getLocalPoint(&rackContent,Point<int>(rowsArea.getX(),y));auto right=getLocalPoint(&rackContent,Point<int>(rowsArea.getRight(),y));g.saveState();g.reduceClipRegion(rackView.getBounds());g.setColour(a);g.drawLine((float)left.x,(float)left.y,(float)right.x,(float)right.y,3.f);g.restoreState();
    }
private:
    Rectangle<int> row(int i)const{int a=rowsArea.getHeight()*i/Count,b=rowsArea.getHeight()*(i+1)/Count;return {rowsArea.getX(),rowsArea.getY()+a,rowsArea.getWidth(),b-a};}
    int indexOf(int id)const{for(int i=0;i<Count;++i)if(state.order[i]==id)return i;return -1;}
    void refresh(){
        available=p.getStudioRack(target,peerId,state);
        if(!available){dragFrom=dragTo=-1;heading.setText("Participant disconnected",dontSendNotification);}
        else heading.setText(state.name+" / FX Rack",dontSendNotification);
        note.setText(available?(status.isNotEmpty()?status:"Input at top / Drag grip / Output at bottom"):"This participant's rack is no longer available.",dontSendNotification);
        reset.setEnabled(available);saveButton.setEnabled(available);loadButton.setEnabled(available);presetChoice.setEnabled(available);presetName.setEnabled(available);
        for(int i=0;i<Count;++i)slots[state.order[i]]->update(state.enabled[state.order[i]],available,i,state.modMode);
        resized();repaint();
    }
    void timerCallback()override{if(!detail&&dragFrom<0)refresh();}
    void refreshPresets(){presetChoice.clear(dontSendNotification);files=presetDirectory().findChildFiles(File::findFiles,false,"*.xml");for(int i=0;i<files.size();++i)presetChoice.addItem(files[i].getFileNameWithoutExtension(),i+1);}
    void saveChain(){if(!available)return;auto name=File::createLegalFileName(presetName.getText().trim());if(name.isEmpty()){status="Enter a chain name first.";refresh();return;}Chain c;auto dir=presetDirectory();if(!p.getStudioRackChain(target,peerId,c)||!dir.createDirectory().wasOk()){status="Could not save chain.";refresh();return;}auto file=dir.getNonexistentChildFile(name,".xml",false);if(!StudioRack::save(c,file)){status="Could not save chain.";refresh();return;}refreshPresets();for(int i=0;i<files.size();++i)if(files[i]==file)presetChoice.setSelectedId(i+1,dontSendNotification);presetName.clear();status="Saved: "+file.getFileNameWithoutExtension();refresh();}
    void loadChain(){int i=presetChoice.getSelectedId()-1;if(!available||i<0||i>=files.size()){status="Choose a saved chain first.";refresh();return;}Chain c;if(StudioRack::load(c,files[i])&&p.applyStudioRackChain(target,peerId,c))status="Loaded: "+files[i].getFileNameWithoutExtension();else status="Could not load chain.";refresh();}
    void toggle(int id,bool on){if(available)p.setStudioRackEnabled(target,peerId,id,on);refresh();}
    void reorder(int from,int to){
        if(!available||from<0||to<0||from==to||from>=Count||to>=Count)return;
        auto order=state.order;int id=order[from];if(from<to)for(int i=from;i<to;++i)order[i]=order[i+1];else for(int i=from;i>to;--i)order[i]=order[i-1];order[to]=id;
        p.setStudioRackOrder(target,peerId,order);refresh();
    }
    void move(int id,int offset){int i=indexOf(id);reorder(i,i+offset);}
    void beginDrag(int id){dragFrom=dragTo=indexOf(id);repaint();}
    void drag(float y){if(dragFrom<0)return;int at=getLocalPoint(&rackContent,Point<int>(0,(int)y)).y;int scroll=rackView.getViewPositionY();if(at>rackView.getBottom()-24)rackView.setViewPosition(0,scroll+12);else if(at<rackView.getY()+24)rackView.setViewPosition(0,scroll-12);y+=rackView.getViewPositionY()-scroll;dragTo=jlimit(0,Count-1,(int)((y-rowsArea.getY())*Count/jmax(1,rowsArea.getHeight())));repaint();}
    void endDrag(){int from=dragFrom,to=dragTo;dragFrom=dragTo=-1;reorder(from,to);repaint();}
    void open(int id){
        if(!available||detail)return;
        Component::SafePointer<Panel> safe(this);
        auto back=[safe]{MessageManager::callAsync([safe]{if(safe)safe->returnToRack();});};
        if(id==EQ){auto panel=std::make_unique<StudioEQ::Editor>(p,target==Mic?1:target==Phone?2:target==Master?3:4,peerKey,peerId);panel->setRackReturn(back);panel->setActive(true);detail=std::move(panel);}
        else if(id==Modulation){auto panel=std::make_unique<StudioModulation::Panel>(p,target,peerId);panel->setRackReturn(back);detail=std::move(panel);}
        else if(id==Delay){auto panel=std::make_unique<StudioDelay::Panel>(p,target==Mic?1:target==Phone?2:target==Master?3:4,peerId);panel->setRackReturn(back);detail=std::move(panel);}
        else if(id==Reverb){auto panel=std::make_unique<StudioReverb::Panel>(p,target==Mic?StudioReverb::MicInsert:target==Phone?StudioReverb::PhoneInsert:target==Master?StudioReverb::MasterInsert:StudioReverb::PeerInsert,peerId);panel->setRackReturn(back);detail=std::move(panel);}
        else if(id==Pitch){auto panel=std::make_unique<StudioPitch::Panel>(p,target,peerId);panel->setRackReturn(back);detail=std::move(panel);}
        if(!detail)return;
        rackView.setVisible(false);close.setButtonText("Rack");
        detailView.setViewedComponent(detail.get(),false);detailView.setVisible(true);detailView.setViewPosition(0,0);resized();
    }
    void returnToRack(){
        detailView.setViewedComponent(nullptr,false);detail.reset();detailView.setVisible(false);
        rackView.setVisible(true);close.setButtonText("Close");refresh();
    }
    SonobusAudioProcessor& p;int target;uint64_t peerId;String peerKey;Snapshot state;bool available=false;
    Label heading,note;TextButton close,reset,saveButton,loadButton;TextEditor presetName;ComboBox presetChoice;Array<File> files;String status;
    Component rackContent;Viewport rackView;std::array<std::unique_ptr<Slot>,Count> slots;Rectangle<int> rowsArea;int dragFrom=-1,dragTo=-1;
    std::unique_ptr<Component> detail;Viewport detailView;
};
inline void launch(Component& anchor,SonobusAudioProcessor& processor,int target,uint64_t peerId=0,const String& key={}){
    auto* parent=anchor.findParentComponentOfClass<AudioProcessorEditor>();if(!parent)return;
    Component::SafePointer<AudioProcessorEditor> safe(parent);auto* p=&processor;
    ModalComponentManager::getInstance()->cancelAllModalComponents();
    Timer::callAfterDelay(120,[safe,p,target,peerId,key]{if(!safe||Component::getCurrentlyModalComponent()!=nullptr)return;auto panel=std::make_unique<Panel>(*p,target,peerId,key);panel->setSize(jmax(180,safe->getWidth()-22),jmin(620,jmax(220,safe->getHeight()-44)));auto& box=CallOutBox::launchAsynchronously(std::move(panel),safe->getLocalBounds().withSizeKeepingCentre(2,2),safe.getComponent(),false);box.setDismissalMouseClicksAreAlwaysConsumed(true);});
}
}
#endif
