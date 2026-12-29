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

    // Lower Card 3-Tab Switcher: AMP ENV | PAD FX | LAYERS / SEQ
    put(tabEnvBtn,24,681,82,24);
    put(tabFxBtn,110,681,74,24);
    put(tabLayersSeqBtn,188,681,104,24);
    tabEnvBtn.getProperties().set("accent","eab354");
    tabFxBtn.getProperties().set("accent","42b8d4");
    tabLayersSeqBtn.getProperties().set("accent","c78cff");
    tabEnvBtn.onClick=[this]{ setLowerTab(0); };
    tabFxBtn.onClick=[this]{ setLowerTab(1); };
    tabLayersSeqBtn.onClick=[this]{ setLowerTab(2); };

    put(amp,302,681,84,24);
    put(gate,392,681,84,24);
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

    // Tab 1: Per-Pad FX Strip (TPT SVF Filter, ADAA1 Drive, Pitch Env, Transient)
    static constexpr const char* kFltNames[4]{"OFF","LP12","HP12","BP12"};
    for(int f=0;f<4;++f) {
        auto& b=fltModeBtns[size_t(f)];
        b.setButtonText(kFltNames[f]);
        b.getProperties().set("accent",f==0?"7a8290":"42b8d4");
        b.onClick=[this,f]{
            proc.pads[size_t(selected)].filterMode.store(f,std::memory_order_relaxed);
            refreshPadFxAndLayersUi();
        };
        addChildComponent(b);
        b.setBounds(sidebar+24+f*116,718,110,26);
    }
    velToFltBtn.setClickingTogglesState(true);
    velToFltBtn.getProperties().set("accent","eab354");
    velToFltBtn.setTooltip("Velocity opens LP/BP filter cutoff dynamically");
    velToFltBtn.onClick=[this]{
        proc.pads[size_t(selected)].velToFilter.store(velToFltBtn.getToggleState()?0.75f:0.0f,std::memory_order_relaxed);
        refreshPadFxAndLayersUi();
    };
    addChildComponent(velToFltBtn);
    velToFltBtn.setBounds(sidebar+24,756,118,28);

    const char* fxNames[5]{"Cutoff","Res","Drive","Pitch Env","Transient"};
    const char* fxAcc[5]{"42b8d4","42b8d4","e87b4a","eab354","42c288"};
    for(int k=0;k<5;++k) {
        auto& s=fxKnobs[k];
        s.setName(fxNames[k]);
        s.setLookAndFeel(&lookAndFeel);
        nbundle::configureRotary(s,fxAcc[k],k>=3);
        s.setRotaryParameters(1.22f*MathConstants<float>::pi,2.78f*MathConstants<float>::pi,true);
        s.setTextBoxStyle(Slider::TextBoxBelow,false,92,24);
        s.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
        s.setColour(Slider::textBoxTextColourId,kTextMain);
        if(k==0)      { s.setRange(40.0,18000.0,1.0); s.setSkewFactorFromMidPoint(1200.0); s.setTextValueSuffix(" Hz"); s.setDoubleClickReturnValue(true,18000.0); }
        else if(k==1) { s.setRange(0.0,92.0,1.0); s.setTextValueSuffix(" %"); s.setDoubleClickReturnValue(true,15.0); }
        else if(k==2) { s.setRange(0.0,100.0,1.0); s.setTextValueSuffix(" %"); s.setDoubleClickReturnValue(true,0.0); }
        else if(k==3) { s.setRange(-24.0,24.0,0.5); s.setTextValueSuffix(" st"); s.setDoubleClickReturnValue(true,0.0); }
        else          { s.setRange(-100.0,100.0,1.0); s.setTextValueSuffix(" %"); s.setDoubleClickReturnValue(true,0.0); }
        s.onValueChange=[this,k]{
            auto& p=proc.pads[size_t(selected)];
            const float v=float(fxKnobs[k].getValue());
            if(k==0) p.filterCutoffHz.store(v,std::memory_order_relaxed);
            else if(k==1) p.filterRes.store(v*0.01f,std::memory_order_relaxed);
            else if(k==2) p.drivePct.store(v,std::memory_order_relaxed);
            else if(k==3) p.pitchEnvSt.store(v,std::memory_order_relaxed);
            else          p.transientAmt.store(v,std::memory_order_relaxed);
            repaint(sidebar+148,754,340,76);
        };
        addChildComponent(s);
        s.setBounds(sidebar+507+k*99,710,92,110);
    }

    // Tab 2: Velocity/RR Layers & 16-Step Pattern Sequencer
    static constexpr const char* kLModeNames[3]{"SINGLE","R-ROBIN","VELOCITY"};
    for(int m=0;m<3;++m) {
        auto& b=layerModeBtns[size_t(m)];
        b.setButtonText(kLModeNames[m]);
        b.getProperties().set("accent","c78cff");
        b.onClick=[this,m]{
            auto ls=proc.getPadLayers(selected);
            proc.setPadLayers(selected, ls.layers, static_cast<LayerMode>(m));
            refreshPadFxAndLayersUi();
        };
        addChildComponent(b);
        b.setBounds(sidebar+24+m*82,716,78,24);
    }
    addLayerBtn.getProperties().set("accent","42c288");
    addLayerBtn.setTooltip("Load up to 8 velocity / round-robin samples onto this pad");
    addLayerBtn.onClick=[this]{ addLayersDialog(); };
    addChildComponent(addLayerBtn);
    addLayerBtn.setBounds(sidebar+276,716,118,24);

    clearLayersBtn.getProperties().set("accent","e87b4a");
    clearLayersBtn.onClick=[this]{ proc.clearPadLayers(selected); refreshPadFxAndLayersUi(); message("Pad layers cleared"); };
    addChildComponent(clearLayersBtn);
    clearLayersBtn.setBounds(sidebar+400,716,84,24);

    seqPlayBtn.setClickingTogglesState(true);
    seqPlayBtn.getProperties().set("accent","42c288");
    seqPlayBtn.onClick=[this]{ proc.seqPlaying.store(seqPlayBtn.getToggleState(),std::memory_order_relaxed); };
    seqBpmDownBtn.onClick=[this]{ proc.seqBpm.store(std::clamp(proc.seqBpm.load()-5.f,40.f,240.f),std::memory_order_relaxed); repaint(sidebar+504,681,495,40); };
    seqBpmUpBtn.onClick=[this]{ proc.seqBpm.store(std::clamp(proc.seqBpm.load()+5.f,40.f,240.f),std::memory_order_relaxed); repaint(sidebar+504,681,495,40); };
    seqClearBtn.getProperties().set("accent","e87b4a");
    seqClearBtn.onClick=[this]{
        for(int s=0;s<Processor::kSeqSteps;++s) proc.seqPattern[size_t(selected)][size_t(s)].store(0,std::memory_order_relaxed);
        refreshPadFxAndLayersUi();
    };
    seqExportMidiBtn.getProperties().set("accent","eab354");
    seqExportMidiBtn.setTooltip("Export the 1-bar 16-step pattern of all pads as a standard .mid file");
    seqExportMidiBtn.onClick=[this]{ exportMidiDialog(); };

    addChildComponent(seqPlayBtn);       seqPlayBtn.setBounds(sidebar+512,688,66,24);
    addChildComponent(seqBpmDownBtn);    seqBpmDownBtn.setBounds(sidebar+586,688,26,24);
    addChildComponent(seqBpmUpBtn);      seqBpmUpBtn.setBounds(sidebar+682,688,26,24);
    addChildComponent(seqClearBtn);      seqClearBtn.setBounds(sidebar+864,688,56,24);
    addChildComponent(seqExportMidiBtn); seqExportMidiBtn.setBounds(sidebar+926,688,64,24);

    for(int st=0;st<Processor::kSeqSteps;++st) {
        auto& sb=seqStepBtns[size_t(st)];
        sb.setButtonText(String(st+1));
        sb.getProperties().set("accent",(st%4==0)?"eab354":"42b8d4");
        sb.onClick=[this,st]{
            auto& cell=proc.seqPattern[size_t(selected)][size_t(st)];
            const uint8_t cur=cell.load(std::memory_order_relaxed);
            const uint8_t next=(cur==0)?100:(cur<120?127:0);
            cell.store(next,std::memory_order_relaxed);
            refreshPadFxAndLayersUi();
        };
        addChildComponent(sb);
        sb.setBounds(sidebar+512+st*30,722,27,94);
    }

    const float savedScale=nbundle::loadSavedUiScale("nDrumix",1.0f,0.75f,1.15f);
    scaleIndex=nbundle::nearestScaleIndex(savedScale,kScales);
    applyUiScale(scaleIndex,false);
    setLowerTab(0);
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
    for(auto& s:fxKnobs) s.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}
void Editor::setLowerTab(int tab) {
    lowerTab=jlimit(0,2,tab);
    tabEnvBtn.setToggleState(lowerTab==0,dontSendNotification);
    tabFxBtn.setToggleState(lowerTab==1,dontSendNotification);
    tabLayersSeqBtn.setToggleState(lowerTab==2,dontSendNotification);

    const bool isEnv=(lowerTab==0);
    const bool isFx=(lowerTab==1);
    const bool isSeq=(lowerTab==2);

    amp.setVisible(isEnv);
    gate.setVisible(isEnv);
    graph.setVisible(isEnv);
    for(int i=6;i<11;++i) knobs[i].setVisible(isEnv);

    for(auto& b:fltModeBtns) b.setVisible(isFx);
    velToFltBtn.setVisible(isFx);
    for(auto& s:fxKnobs) s.setVisible(isFx);

    for(auto& b:layerModeBtns) b.setVisible(isSeq);
    addLayerBtn.setVisible(isSeq);
    clearLayersBtn.setVisible(isSeq);
    seqPlayBtn.setVisible(isSeq);
    seqBpmDownBtn.setVisible(isSeq);
    seqBpmUpBtn.setVisible(isSeq);
    seqClearBtn.setVisible(isSeq);
    seqExportMidiBtn.setVisible(isSeq);
    for(auto& sb:seqStepBtns) sb.setVisible(isSeq);

    refreshPadFxAndLayersUi();
    repaint(sidebar+12,674,1000,164);
}
void Editor::refreshPadFxAndLayersUi() {
    auto& p=proc.pads[size_t(selected)];
    const int fm=p.filterMode.load(std::memory_order_relaxed);
    for(int f=0;f<4;++f) fltModeBtns[size_t(f)].setToggleState(f==fm,dontSendNotification);
    velToFltBtn.setToggleState(p.velToFilter.load(std::memory_order_relaxed)>0.1f,dontSendNotification);
    fxKnobs[0].setValue(p.filterCutoffHz.load(std::memory_order_relaxed),dontSendNotification);
    fxKnobs[1].setValue(p.filterRes.load(std::memory_order_relaxed)*100.f,dontSendNotification);
    fxKnobs[2].setValue(p.drivePct.load(std::memory_order_relaxed),dontSendNotification);
    fxKnobs[3].setValue(p.pitchEnvSt.load(std::memory_order_relaxed),dontSendNotification);
    fxKnobs[4].setValue(p.transientAmt.load(std::memory_order_relaxed),dontSendNotification);

    const auto lset=proc.getPadLayers(selected);
    for(int m=0;m<3;++m) layerModeBtns[size_t(m)].setToggleState(int(lset.mode)==m,dontSendNotification);

    seqPlayBtn.setToggleState(proc.seqPlaying.load(std::memory_order_relaxed),dontSendNotification);
    const int curStep=proc.seqCurrentStep.load(std::memory_order_relaxed);
    for(int st=0;st<Processor::kSeqSteps;++st) {
        const uint8_t vel=proc.seqPattern[size_t(selected)][size_t(st)].load(std::memory_order_relaxed);
        auto& sb=seqStepBtns[size_t(st)];
        sb.setToggleState(vel>0,dontSendNotification);
        sb.setButtonText(vel>=120?"!":(vel>0?"*":String(st+1)));
        sb.getProperties().set("accent",st==curStep?"42c288":(vel>=120?"e87b4a":(st%4==0?"eab354":"42b8d4")));
    }
    repaint(sidebar+12,674,1000,164);
}
void Editor::addLayersDialog() {
    if(loading) return;
    chooser=std::make_unique<FileChooser>("Add Velocity / Round-Robin Layers to Pad "+number(selected),proc.browserFolder,"*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::canSelectMultipleItems,
        [safe=SafePointer<Editor>(this),padIdx=selected](const FileChooser& c) {
            auto files=c.getResults();
            if(!safe || files.isEmpty()) return;
            std::vector<PadLayer> layers;
            const int n=std::min(8, files.size());
            for(int i=0;i<n;++i) {
                auto s=Processor::readSample(files[i]);
                if(!s) continue;
                PadLayer ly;
                ly.sample=std::move(s);
                ly.velMin=float(i)/float(n);
                ly.velMax=(i==n-1)?1.0f:(float(i+1)/float(n));
                layers.push_back(std::move(ly));
            }
            if(!layers.empty()) {
                const auto curMode=safe->proc.getPadLayers(padIdx).mode;
                const auto nextMode=(curMode==LayerMode::Single)?LayerMode::Velocity:curMode;
                safe->proc.setPadLayers(padIdx, std::move(layers), nextMode);
                safe->refreshPadFxAndLayersUi();
                safe->message("Added "+String(n)+" layer(s) on pad "+number(padIdx));
            }
        });
}
void Editor::exportMidiDialog() {
    chooser=std::make_unique<FileChooser>("Export 16-Step Drum Pattern as MIDI",File(),"*.mid");
    chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::warnAboutOverwriting|FileBrowserComponent::canSelectFiles,
        [safe=SafePointer<Editor>(this)](const FileChooser& c) {
            auto f=c.getResult();
            if(!safe || f==File()) return;
            if(!f.hasFileExtension(".mid")) f=f.withFileExtension(".mid");
            safe->message(safe->proc.exportSequencerMidi(f)?"Exported MIDI pattern: "+f.getFileName():"Could not export MIDI file");
        });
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
    refreshPadFxAndLayersUi();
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
    const int curStep=proc.seqCurrentStep.load(std::memory_order_relaxed);
    if(curStep!=lastSeqStep) {
        lastSeqStep=curStep;
        if(lowerTab==2) refreshPadFxAndLayersUi();
    }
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
    nbundle::drawCard(g,{12,674,1000,163},{},lowerTab==0?kGold:(lowerTab==1?kCyan:Colour(0xffc78cff)));
    g.setColour(kSurfaceWell);
    g.fillRoundedRectangle(504.f,681.f,495.f,146.f,8);
    for(int i=0;i<6;++i) {
        auto& knob=knobs[i];
        g.setColour(kTextMain);
        g.setFont(Font(FontOptions(15,Font::bold)));
        g.drawText(knob.getName(),knob.getX()-sidebar,knob.getY()-24,knob.getWidth(),24,Justification::centred);
    }
    if(lowerTab==0) {
        for(int i=6;i<11;++i) {
            auto& knob=knobs[i];
            g.setColour(kTextMain);
            g.setFont(Font(FontOptions(15,Font::bold)));
            g.drawText(knob.getName(),knob.getX()-sidebar,knob.getY()-24,knob.getWidth(),24,Justification::centred);
        }
    } else if(lowerTab==1) {
        for(auto& knob:fxKnobs) {
            g.setColour(kTextMain);
            g.setFont(Font(FontOptions(14,Font::bold)));
            g.drawText(knob.getName(),knob.getX()-sidebar,knob.getY()-24,knob.getWidth(),24,Justification::centred);
        }
        const auto infoR=Rectangle<float>(152.f,754.f,333.f,72.f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(infoR,6.f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(infoR,6.f,1.f);
        static constexpr const char* kFm[4]{"OFF","LP12","HP12","BP12"};
        const String fxSummary="TPT SVF: "+String(kFm[std::clamp(pad.filterMode.load(),0,3)])
            +" @ "+String(roundToInt(pad.filterCutoffHz.load()))+" Hz   |   DRIVE: "+String(roundToInt(pad.drivePct.load()))+"%";
        const String dynSummary="PITCH ENV: "+String(pad.pitchEnvSt.load(),1)+" st   |   TRANSIENT: "+String(roundToInt(pad.transientAmt.load()))+"%";
        text(g,fxSummary,162,762,315,24,13,kCyan,true);
        text(g,dynSummary,162,792,315,24,13,kTextMuted,true);
    } else {
        // Tab 2: Velocity/RR Layer list & Sequencer BPM readout
        const auto layerBox=Rectangle<float>(24.f,748.f,461.f,80.f);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(layerBox,6.f);
        g.setColour(kCardBorder);
        g.drawRoundedRectangle(layerBox,6.f,1.f);
        const auto lset=proc.getPadLayers(selected);
        if(lset.layers.empty()) {
            text(g,"Single sample active. Click ADD LAYERS... to stack up to 8 Velocity or Round-Robin hits.",34,774,442,26,12.5f,kTextMuted);
        } else {
            const int n=int(lset.layers.size());
            for(int li=0;li<std::min(4,n);++li) {
                const auto& ly=lset.layers[size_t(li)];
                const String row="L"+String(li+1)+": "+(ly.sample?ly.sample->name:"--")
                    +"  ["+String(roundToInt(ly.velMin*127))+"-"+String(roundToInt(ly.velMax*127))+"]";
                text(g,row,34,752+li*18,220,18,11.5f,kTextMain);
            }
            for(int li=4;li<std::min(8,n);++li) {
                const auto& ly=lset.layers[size_t(li)];
                const String row="L"+String(li+1)+": "+(ly.sample?ly.sample->name:"--")
                    +"  ["+String(roundToInt(ly.velMin*127))+"-"+String(roundToInt(ly.velMax*127))+"]";
                text(g,row,258,752+(li-4)*18,220,18,11.5f,kTextMain);
            }
        }
        g.setColour(kGoldBright);
        g.setFont(Font(FontOptions(13.f,Font::bold)));
        g.drawText(String(roundToInt(proc.seqBpm.load()))+" BPM",614,688,66,24,Justification::centred);
        text(g,"16-STEP PAD SEQ",714,688,144,24,12,kTextMuted,true);
    }
    if(pad.start->get()>=pad.end->get())
        text(g,"Move Start before End to hear this pad",519,641,480,20,14,kCoral);
    else if(!proc.enabled(pad.output->get()-1))
        text(g,"Out "+number(pad.output->get()-1)+" is disabled in the DAW. Playing through Out 1.",519,641,480,20,14,kCoral);
    else text(g,"Right-click a knob to type a value. Double-click to reset.",519,641,480,20,14,kTextMuted);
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
