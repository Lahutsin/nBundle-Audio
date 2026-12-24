#include "PluginEditor.h"
#include "NBundleTheme.h"
namespace drumix {
using namespace nbundle::theme;
static void text(Graphics& g,String s,int x,int y,int w,int h,float size,Colour colour,bool bold=false) {
    g.setColour(colour);
    g.setFont(Font(FontOptions(size,bold?Font::bold:Font::plain)));
    g.drawText(s,x,y,w,h,Justification::centredLeft,true);
}
static String number(int i) {return String(i+1).paddedLeft('0',2);}
static String midiName(int note) {return MidiMessage::getMidiNoteName(note,true,true,3);}
static Colour accent(int i) {
    constexpr uint32 palette[]={0xffeab354,0xff65caaa,0xff75b5ed,0xffc79bfa};
    return Colour(palette[i/8]);
}
void Tile::paint(Graphics& g) {
    auto r=getLocalBounds().toFloat().reduced(1);
    auto colour=accent(index);
    auto base=(sound?kCardBg:kSurfaceWell).interpolatedWith(colour,selected?.14f:.02f);
    g.setColour(base.interpolatedWith(colour,glow*.48f));
    g.fillRoundedRectangle(r,8);
    g.setColour(hover?kEmerald:selected?colour:kBorderLight);
    g.drawRoundedRectangle(r,8,selected || hover?2:1);

    text(g,number(index),11,5,34,20,14,colour,true);
    text(g,midiName(firstNote+index),78,5,34,20,13,kTextMuted);
    if(muted || solo) text(g,muted?"M":"S",50,5,16,20,13,muted?kCoral:kEmerald,true);
    text(g,sound?sound->name:"+ Drop",11,25,94,25,16,muted?kTextMuted:kTextMain,true);
    if(sound) {
        g.setColour(colour.withAlpha(muted?.18f:.72f));
        for(int x=0;x<55;++x) {
            float h=jlimit(1.f,14.f,20*sound->peaks[x*320/55]);
            g.fillRect(float(x+11),61-h*.5f,1.f,h);
        }
        text(g,"Out "+String(output),70,51,42,20,12,kTextMuted);
    }
}
void Tile::mouseDown(const MouseEvent& e) {
    if(!e.mods.isPopupMenu()) play();
}
Editor::Editor(Processor& p):AudioProcessorEditor(p),proc(p),browser(p) {
    setLookAndFeel(&lookAndFeel);
    setSize(sidebar+1024,838);
    addAndMakeVisible(browser);
    browser.onLoad=[this](int pad,Sound sound,File file) {
        if(loading) return;
        if(!sound) {
            if(file!=File()) importFiles({file.getFullPathName()},pad);
            return;
        }
        proc.replace(pad,sound);
        select(pad);
        message(sound->name+" loaded on pad "+number(pad));
    };
    auto put=[this](Component& c,int x,int y,int w,int h=30) {
        addAndMakeVisible(c);
        c.setBounds(x+sidebar,y,w,h);
    };
    put(open,456,18,78);put(save,540,18,78);put(factory,624,18,56);
    put(separate,686,18,104);put(stop,796,18,62);put(scaleBtn,864,18,54);
    put(outputMeter,924,18,76,30);
    open.setTooltip("Open a portable .ndkit drum kit");
    save.setTooltip("Save all 32 pads & samples as a portable .ndkit file");
    factory.setTooltip("Restore factory kit or empty all pads");
    separate.setTooltip("Toggle between Out 1 stereo sum and individual 1-32 stereo outputs");
    stop.setTooltip("Silence all playing drum voices and preview audio");
    stop.getProperties().set("accent","e87b4a");
    scaleBtn.setTooltip("Cycle UI scale (75% / 85% / 100% / 115%)");
    open.onClick=[this]{kitDialog(false);};
    save.onClick=[this]{kitDialog(true);};
    stop.onClick=[this]{browser.silence();proc.panic=true;};
    scaleBtn.onClick=[this]{applyUiScale((scaleIndex+1)%int(kScales.size()),true);};
    factory.onClick=[this]{
        PopupMenu m; m.addItem(1,"Restore 32 built-in drums");m.addItem(2,"Empty all pads");
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(factory),[safe=SafePointer<Editor>(this)](int choice) {
            if(safe && choice && !safe->loading) {
                safe->proc.resetKit(choice==1);
                safe->select(0);
                safe->message(choice==1?"Factory drums restored":"Drop a selection of samples onto pad 01");
            }
        });
    };
    separate.onClick=[this] {
        bool split=true;
        for(int i=0;i<count;++i) if(proc.pads[i].output->get()!=i+1) split=false;
        if(split) for(auto& pad:proc.pads) *pad.output=1;
        else proc.routeSeparate();
        message(split?"All pads now play through Out 1":"Enable additional stereo outputs in your DAW. Inactive pairs play through Out 1.");
    };
    for(int i=0;i<count;++i) {
        auto& t=tiles[i];
        put(t,24+i%8*123,93+i/8*83,115,76);
        t.index=i;
        t.drop=[this,i](int row){browser.assign(row,i);};
        t.lift=[this,i]{proc.previewOff.fetch_or(uint32_t(1)<<i);};
        t.play=[this,i]{browser.silence();select(i);proc.preview(i);};
        t.setTitle("Pad "+number(i));
    }
    put(load,296,447,115);put(clear,419,447,66);
    put(mute,751,447,72);put(solo,830,447,72);put(reverse,909,447,91);
    mute.getProperties().set("accent","e87b4a");
    solo.getProperties().set("accent","42c288");
    reverse.getProperties().set("accent","4ea8e8");
    load.onClick=[this]{browse(selected);};
    clear.onClick=[this]{if(!loading) {proc.replace(selected,{});message("Pad cleared");}};
    for(auto* button:{&mute,&solo,&reverse}) button->setClickingTogglesState(true);
    put(choke,183,622,144);put(output,342,622,143);
    choke.addItem("Off",1);
    for(int i=1;i<=8;++i) choke.addItem("Group "+String(i),i+1);
    for(int i=0;i<count;++i) output.addItem("Out "+number(i),i+1);
    put(amp,24,681,105,26);
    put(gate,137,681,105,26);
    amp.getProperties().set("accent","eab354");
    gate.getProperties().set("accent","42c288");
    amp.setClickingTogglesState(true);
    gate.setClickingTogglesState(true);
    gate.onClick=[this]{graph.enable();};
    put(graph,24,711,461,121);
    const char* names[]={"Gain","Pan","Tune","Tail","Start","End","Attack","Hold","Decay","Sustain","Release"};
    for(int i=0;i<11;++i) {
        auto& s=knobs[i];
        if(i<6) put(s,506+i*83,520,76,102);
        else {
            put(s,507+(i-6)*99,710,92,110);
            s.onDragStart=[this]{graph.enable();};
        }
        s.setName(names[i]);
        s.setLookAndFeel(&lookAndFeel);
        nbundle::configureRotary(s,i<2?"eab354":i<4?"75b5ed":i<6 || i==10?"65caaa":"eab354",i==1 || i==2);
        s.setRotaryParameters(1.22f*MathConstants<float>::pi,2.78f*MathConstants<float>::pi,true);
        s.setTextBoxStyle(Slider::TextBoxBelow,false,i<6?76:92,24);
        s.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
        s.setColour(Slider::textBoxTextColourId,kTextMain);
    }
    const float savedScale=nbundle::loadSavedUiScale("nDrumix",1.0f,0.75f,1.15f);
    scaleIndex=nbundle::nearestScaleIndex(savedScale,kScales);
    applyUiScale(scaleIndex,false);
    select(0);
    message("Click to play    /    Drop one or more files on a pad    /    MIDI 36-67  /  C1-G3");
    timerCallback();
    startTimerHz(30);
}
Editor::~Editor() {
    if(trim) trim->endChangeGesture();
    stopTimer();
    pool.removeAllJobs(true,1000);
    for(auto& s:knobs) s.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}
void Editor::applyUiScale(int newScaleIndex,bool persist) {
    scaleIndex=jlimit(0,int(kScales.size())-1,newScaleIndex);
    const float sc=kScales[size_t(scaleIndex)];
    scaleBtn.setButtonText(kScaleLabels[size_t(scaleIndex)]);
    setScaleFactor(sc);
    if(persist) nbundle::saveUiScale("nDrumix",sc);
}
void Editor::select(int i) {
    selected=i;
    browser.setTarget(i);
    auto& p=proc.pads[i];
    RangedAudioParameter* params[]={p.gain,p.pan,p.pitch,p.decay,p.start,p.end,p.attack,p.hold,p.fall,p.sustain,p.tail};
    graph.bind(p);
    for(int j=0;j<11;++j) {
        knobLinks[j].reset();
        knobLinks[j]=std::make_unique<SliderParameterAttachment>(*params[j],knobs[j]);
        knobs[j].setTextValueSuffix(j==0?" dB":j==2?" st":j>=6 && j!=9?" ms":" %");
        knobs[j].setDoubleClickReturnValue(true,params[j]->convertFrom0to1(params[j]->getDefaultValue()));
    }
    buttons[0]=std::make_unique<ButtonParameterAttachment>(*p.mute,mute);
    buttons[1]=std::make_unique<ButtonParameterAttachment>(*p.solo,solo);
    buttons[2]=std::make_unique<ButtonParameterAttachment>(*p.reverse,reverse);
    buttons[3]=std::make_unique<ButtonParameterAttachment>(*p.ampEnabled,amp);
    buttons[4]=std::make_unique<ButtonParameterAttachment>(*p.gate,gate);
    boxes[0]=std::make_unique<ComboBoxParameterAttachment>(*p.choke,choke);
    boxes[1]=std::make_unique<ComboBoxParameterAttachment>(*p.output,output);
    for(auto& t:tiles) t.selected=t.index==i;
    repaint();
}
void Editor::timerCallback() {
    auto rev=proc.revision.load();
    bool split=true;
    int active=0;
    for(int i=0;i<count;++i) {
        active+=proc.enabled(i);
        auto& t=tiles[i]; auto& p=proc.pads[i];
        if(t.output!=p.output->get() || t.muted!=p.mute->get() ||
           t.solo!=p.solo->get() || t.glow>0 || p.flash.load()!=seen[i] || revision!=rev) {
            t.repaint();
            if(i==selected) repaint(sidebar+12,432,1000,235);
        }
        if(revision!=rev) t.sound=proc.sound(i);
        int serial=p.flash.load();
        if(serial!=seen[i]) {t.glow=1;seen[i]=serial;}
        else t.glow=std::max(0.f,t.glow-.13f);
        t.output=p.output->get();
        t.muted=p.mute->get();t.solo=p.solo->get();
        if(t.output!=i+1) split=false;
    }
    auto& p=proc.pads[selected];
    auto sound=tiles[selected].sound;
    float ms=sound?1000.f*sound->data.getNumSamples()/sound->rate:0;
    graph.setDuration(ms*std::max(0.f,p.end->get()-p.start->get())*.01f*std::exp2(-p.pitch->get()/12.f));
    std::array<float,7> env{p.attack->get(),p.hold->get(),p.fall->get(),p.sustain->get(),p.tail->get(),
                            float(p.ampEnabled->get()),float(p.gate->get())};
    if(previousEnv!=env) {previousEnv=env;repaint(sidebar+12,675,1000,163);}
    if(previousStart!=p.start->get() || previousEnd!=p.end->get()) {
        previousStart=p.start->get();
        previousEnd=p.end->get();
        repaint(sidebar+12,432,1000,235);
    }
    outputMeter.setLevels(proc.outPeakDbL.load(std::memory_order_relaxed),
                          proc.outPeakDbR.load(std::memory_order_relaxed));
    if(active!=previousActive) {previousActive=active; repaint(sidebar+860,54,155,30);}
    revision=rev;
    separate.setButtonText(split?"All to Out 1":"Split 1-32");
}
void Editor::mouseDown(const MouseEvent& e) {
    if(!Rectangle<int>(sidebar+24,490,461,96).contains(e.getPosition())) return;
    auto& p=proc.pads[selected];
    float x=(e.x-sidebar-29)/4.5f;
    trim=std::abs(x-p.start->get())<std::abs(x-p.end->get())?p.start:p.end;
    trim->beginChangeGesture();
    mouseDrag(e);
}
void Editor::mouseDrag(const MouseEvent& e) {
    if(!trim) return;
    auto& p=proc.pads[selected];
    float x=(e.x-sidebar-29)/4.5f;
    x=trim==p.start?jlimit(0.f,p.end->get()-.1f,x):jlimit(p.start->get()+.1f,100.f,x);
    trim->setValueNotifyingHost(trim->convertTo0to1(x));
}
void Editor::mouseUp(const MouseEvent&) {
    if(trim) trim->endChangeGesture();
    trim=nullptr;
}
void Editor::paint(Graphics& g) {
    g.fillAll(kBgObsidian);
    g.setOrigin(sidebar,0);
    text(g,"nDrumix",24,10,155,42,31,kGoldBright,true);
    text(g,"nBundle Audio   /   Drum sampler",176,17,300,31,16,kTextMuted);
    text(g,status,25,58,825,24,15,kTextMain);
    int active=0;
    for(int i=0;i<count;++i) active+=proc.enabled(i);
    text(g,String(active)+" / 32 outputs",883,58,124,24,15,kEmerald,true);
    nbundle::drawCard(g,{12,432,1000,235},{},kGold);
    auto& pad=proc.pads[selected];
    auto& t=tiles[selected];
    auto colour=accent(selected);
    text(g,number(selected),24,445,39,34,22,colour,true);
    text(g,t.sound?t.sound->name:"Empty pad",65,445,222,34,20,kTextMain,true);
    nbundle::theme::drawOledFrame(g,{24.f,490.f,461.f,96.f},colour,6.f);
    if(t.sound) {
        int a=roundToInt(pad.start->get()*4.5f),b=roundToInt(pad.end->get()*4.5f);
        for(int i=0;i<450;++i) {
            float h=jlimit(1.f,80.f,92*t.sound->peaks[i*320/450]);
            g.setColour(i>=a && i<b?colour:kBorderLight);
            g.fillRect(float(i+29),539-h/2,1.f,h);
        }
        g.setColour(kTextMain);
        g.drawVerticalLine(29+a,496,580);g.drawVerticalLine(29+b,496,580);
    } else text(g,"Drop a drum sample on the selected pad",55,514,400,42,17,kTextMuted);
    text(g,"MIDI NOTE",24,594,136,24,13,kTextMuted,true);
    text(g,midiName(firstNote+selected)+"   /   "+String(firstNote+selected),25,622,144,30,17,kGoldBright,true);
    text(g,"CHOKE",183,594,136,24,13,kTextMuted,true);
    text(g,"OUTPUT",342,594,136,24,13,kTextMuted,true);
    for(int pair=0;pair<3;++pair) {
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(504.f+166*pair,490.f,163.f,141.f,8.f);
    }
    nbundle::drawCard(g,{12,674,1000,163},{},kGold);
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(504.f,681.f,495.f,146.f,8);
    for(auto& knob:knobs) {
        g.setColour(kTextMain);
        g.setFont(Font(FontOptions(15,Font::bold)));
        g.drawText(knob.getName(),knob.getX()-sidebar,knob.getY()-24,knob.getWidth(),24,Justification::centred);
    }
    if(pad.start->get()>=pad.end->get())
        text(g,"Move Start before End to hear this pad",519,641,480,20,14,kCoral);
    else if(!proc.enabled(pad.output->get()-1))
        text(g,"Out "+number(pad.output->get()-1)+" is disabled in the DAW. Playing through Out 1.",519,641,480,20,14,kCoral);
    else text(g,"Right-click a knob to type a value. Double-click to reset.",519,641,480,20,14,kTextMuted);
    text(g,pad.gate->get()?"Gate  /  Release on note-off":"One Shot  /  Drag the dots",254,680,235,28,14,kTextMuted);
}
int Editor::tileAt(int x,int y) const {
    for(auto& t:tiles) if(t.getBounds().contains(x,y)) return t.index;
    return -1;
}
bool Editor::isInterestedInFileDrag(const StringArray& files) {
    return !loading && files.size()>0;
}
void Editor::fileDragMove(const StringArray&,int x,int y) {
    int target=tileAt(x,y);
    for(auto& t:tiles) t.hover=t.index==target;
    repaint();
}
void Editor::fileDragExit(const StringArray&) {
    for(auto& t:tiles) t.hover=false;
    repaint();
}
void Editor::filesDropped(const StringArray& files,int x,int y) {
    fileDragExit(files);
    int target=tileAt(x,y);
    if(target<0) {message("Drop files directly onto a pad");return;}
    importFiles(files,target);
}
void Editor::importFiles(StringArray files,int first) {
    if(loading || files.isEmpty()) return;
    if(files.size()>count-first) {message("Not enough pads from this position. Drop fewer files or start earlier.");return;}
    loading=true;
    message("Reading samples...");
    pool.addJob([safe=SafePointer<Editor>(this),files,first] {
        Kit batch;
        int n=0;
        for(auto& path:files) {
            auto s=Processor::readSample(File(path));
            if(!s) break;
            batch[n++]=s;
        }
        MessageManager::callAsync([safe,batch,first,n,total=files.size(),last=File(files[files.size()-1])] {
            if(!safe) return;
            safe->loading=false;
            if(n!=total) {safe->message("Import cancelled. Use mono or stereo audio up to 12 seconds per file.");return;}
            for(int j=0;j<n;++j) safe->proc.replace(first+j,batch[j]);
            safe->browser.followImport(last);
            safe->select(first);
            safe->message("Loaded "+String(n)+" sound(s) starting on pad "+number(first));
        });
    });
}
void Editor::browse(int first) {
    if(loading) return;
    chooser=std::make_unique<FileChooser>("Load drums starting on pad "+number(first),proc.browserFolder,"*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::canSelectMultipleItems,
        [safe=SafePointer<Editor>(this),first](const FileChooser& c) {
            StringArray files;
            for(auto& f:c.getResults()) files.add(f.getFullPathName());
            if(safe) safe->importFiles(files,first);
        });
}
void Editor::kitDialog(bool writing) {
    if(loading) return;
    chooser=std::make_unique<FileChooser>(writing?"Save portable kit":"Open portable kit",File(),"*.ndkit");
    int flags=writing?(FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting):FileBrowserComponent::openMode;
    chooser->launchAsync(flags|FileBrowserComponent::canSelectFiles,[safe=SafePointer<Editor>(this),writing](const FileChooser& c) {
        auto file=c.getResult();
        if(!safe || file==File()) return;
        MemoryBlock data;
        if(writing) {
            safe->proc.getStateInformation(data);
            auto dest=file.withFileExtension(".ndkit");
            if(dest!=file && dest.existsAsFile()) {safe->message("Select the existing .ndkit file to confirm replacement");return;}
            safe->message(dest.replaceWithData(data.getData(),data.getSize())?"Kit saved with all samples":"Could not save kit");
        } else {
            if(file.getSize()>600000000 || !file.loadFileAsData(data) || !safe->proc.restore(data.getData(),int(data.getSize()))) {
                safe->message("Could not open kit. Current sounds kept.");return;
            }
            safe->select(0);
            safe->message(file.getFileNameWithoutExtension());
        }
    });
}
AudioProcessorEditor* Processor::createEditor() {return new Editor(*this);}
}
