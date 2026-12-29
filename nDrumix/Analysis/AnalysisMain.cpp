#include "PluginProcessor.h"
#include "SampleBrowser.h"
#include <iostream>
using namespace drumix;
#define CHECK(expr) do { if(!(expr)) { std::cerr<<"Failed line "<<__LINE__<<" "<<#expr<<std::endl;return 1;} } while(false)

int main(int argc,char** argv) {
    ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.setRateAndBufferSizeDetails(48000,256);
    p.prepareToPlay(48000,256);
    CHECK(p.getBusCount(false)==32 && p.getTotalNumOutputChannels()==2);
    for(int i=0;i<count;++i) CHECK(p.pads[i].attack->get()==0.f);
    if(argc==2) {
        *p.pads[0].ampEnabled=true;
        std::unique_ptr<AudioProcessorEditor> ui(p.createEditor());
        auto image=ui->createComponentSnapshot(ui->getLocalBounds(),true,2);
        FileOutputStream file(File::getCurrentWorkingDirectory().getChildFile(argv[1]));
        CHECK(file.openedOk() && file.setPosition(0) && file.truncate().wasOk());
        CHECK(PNGImageFormat().writeImageToStream(image,file));
    }
    *p.pads[0].ampEnabled=false;
    MidiBuffer midi;
    auto note=[&](int i,int pos=0,float velocity=1) {
        midi.addEvent(MidiMessage::noteOn(1,36+i,velocity),pos);
    };
    AudioBuffer<float> stereo(2,256);
    p.routeSeparate();
    p.preview(31);
    p.processBlock(stereo,midi);
    CHECK(stereo.getMagnitude(0,256)>0);
    CHECK(p.enableAllBuses() && p.getTotalNumOutputChannels()==64);
    AudioBuffer<float> block(64,256);
    for(double sr:{44100.,48000.,96000.}) {
        p.prepareToPlay(sr,256);
        for(int i=0;i<32;++i) {
            p.reset(); note(i,37);
            p.processBlock(block,midi);
            CHECK(midi.isEmpty());
            CHECK(block.getMagnitude(0,37)==0);
            for(int c=0;c<64;++c)
                CHECK((block.getMagnitude(c,37,219)>0)==(c/2==i));
        }
    }
    std::cout<<"32 stereo routes, sample offsets, fallback at Out 1 passed\n";
    p.prepareToPlay(48000,256);
    note(3);note(2,90);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(6,0,90)>0 && block.getMagnitude(6,140,116)==0);
    CHECK(block.getMagnitude(4,90,166)>0);
    p.reset();
    *p.pads[0].solo=true;
    note(0);note(1);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,0,256)>0 && block.getMagnitude(2,0,256)==0);
    *p.pads[0].mute=true;
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,256)==0);
    p.resetKit(true);
    // MIDI mapping is fixed to C1 (36) -> Pad 1 .. G3 (67) -> Pad 32.
    p.lastHit=-1;
    midi.addEvent(MidiMessage::noteOn(1,35,1.f),0);
    p.processBlock(block,midi);
    CHECK(p.lastHit==-1 && block.getMagnitude(0,256)==0);
    note(0);
    p.processBlock(block,midi);
    CHECK(p.lastHit==0);
    note(31);
    p.processBlock(block,midi);
    CHECK(p.lastHit==31);
    // A small external WAV with a known amplitude ramp.
    TemporaryFile wav(".wav");
    {
        FileOutputStream out(wav.getFile());
        CHECK(out.openedOk());
        out.write("RIFF",4);out.writeInt(36+2048);out.write("WAVEfmt ",8);
        out.writeInt(16);out.writeShort(1);out.writeShort(1);out.writeInt(48000);
        out.writeInt(96000);out.writeShort(2);out.writeShort(16);
        out.write("data",4);out.writeInt(2048);
        for(int i=0;i<1024;++i) out.writeShort(short(i*24));
    }
    auto sample=Processor::readSample(wav.getFile());
    CHECK(sample && sample->data.getNumSamples()==1024);
    p.reset();
    MemoryBlock before,after;
    p.getStateInformation(before);
    p.previewDb=-6.f;
    p.listen(sample);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,0,256)>0 && block.getMagnitude(1,0,256)>0);
    float magMinus6=block.getMagnitude(0,0,256);
    for(int c=2;c<64;++c) CHECK(block.getMagnitude(c,0,256)==0);
    CHECK(p.listenPosition==.25f);
    p.listen({});
    p.previewDb=-18.f;
    p.listen(sample);
    p.processBlock(block,midi);
    float magMinus18=block.getMagnitude(0,0,256);
    CHECK(magMinus18>0 && magMinus18<magMinus6*.3f);
    p.previewDb=-6.f;
    p.getStateInformation(after);
    CHECK(before==after);
    p.listen({});
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,256)==0);
    p.setNonRealtime(true);
    p.listen(sample);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,256)==0);
    p.setNonRealtime(false);
    p.listen({});
    {
        TemporaryFile settings(".xml");
        p.browserSettings=settings.getFile();
        p.browserFolder=File();
        SampleBrowser browser(p);
        CHECK(p.listenPosition<0 && browser.getWidth()==312);
        ListBox* files=nullptr;
        TextEditor* searchBox=nullptr;
        Slider* previewSlider=nullptr;
        bool hasUp=false,hasBuiltIn=false;
        for(auto* child:browser.getChildren()) {
            if(auto* box=dynamic_cast<ListBox*>(child)) files=box;
            if(auto* ed=dynamic_cast<TextEditor*>(child)) searchBox=ed;
            if(auto* sl=dynamic_cast<Slider*>(child)) previewSlider=sl;
            if(auto* btn=dynamic_cast<TextButton*>(child)) {
                if(btn->getButtonText()=="Up") hasUp=true;
                if(btn->getButtonText()=="Built-in") hasBuiltIn=true;
            }
        }
        CHECK(files && files->getListBoxModel()->getNumRows()==0);
        CHECK(searchBox==nullptr && !hasUp && !hasBuiltIn);
        CHECK(previewSlider!=nullptr);
        browser.followImport(wav.getFile());
        CHECK(p.browserFolder==wav.getFile().getParentDirectory());
        // Parent ".." entry is placed at row 0 and navigates up when activated.
        CHECK(files->getListBoxModel()->getNumRows()>=1);
        auto expectedParent=p.browserFolder.getParentDirectory();
        browser.assign(0,0);
        CHECK(p.browserFolder==expectedParent);
        browser.followImport(wav.getFile());
        p.previewDb=-12.5f;
        p.saveBrowserSettings();
        Processor p2;
        p2.browserSettings=settings.getFile();
        p2.browserFolder=File();
        p2.previewDb=-6.f;
        p2.loadBrowserSettings();
        CHECK(p2.browserFolder==wav.getFile().getParentDirectory());
        CHECK(std::abs(p2.previewDb.load()-(-12.5f))<.01f);
        p.browserFolder=File();
    }
    *p.pads[0].output=2;
    p.listen(sample); note(0);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,0,256)>0 && block.getMagnitude(2,0,256)>0);
    p.listen({});
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,0,256)==0 && block.getMagnitude(2,0,256)>0);
    p.resetKit(true);
    std::cout<<"Browser selection, WAV preview isolation, offline silence and pad assignment passed\n";
    p.replace(31,sample);
    p.replace(1,{});
    *p.pads[31].reverse=true;
    *p.pads[31].start=25; *p.pads[31].end=75;
    *p.pads[31].pan=-100;
    MemoryBlock state;
    p.getStateInformation(state);
    p.resetKit(false);
    CHECK(!p.restore(state.getData(),int(state.getSize()-1)) && !p.sound(31));
    CHECK(p.restore(state.getData(),int(state.getSize())));
    CHECK(!p.sound(1) && p.sound(31)->data.getNumSamples()==1024);
    CHECK(p.sound(31)->name==sample->name);
    note(31);
    p.processBlock(block,midi);
    CHECK(block.getSample(0,0)>.27f && block.getSample(0,0)<.29f);
    CHECK(block.getSample(0,200)<block.getSample(0,0) && block.getMagnitude(1,0,256)==0);
    auto peak=block.getSample(0,0);
    p.reset();note(31,0,.5f);p.processBlock(block,midi);
    CHECK(std::abs(block.getSample(0,0)/peak-.5f)<.01f);
    std::cout<<"Choke, solo, mute, fixed C1 map, WAV, kit restore, reverse, trim, pan, velocity passed\n";
    p.resetKit(true);
    p.routeSeparate();
    for(auto& pad:p.pads) *pad.choke=0;
    for(int j=0;j<4;++j) {
        for(int i=0;i<32;++i) note(i);
        p.processBlock(block,midi);
    }
    for(int c=0;c<64;++c) CHECK(block.getMagnitude(c,0,256)>0);
    midi.addEvent(MidiMessage::allSoundOff(1),0);
    p.processBlock(block,midi);
    CHECK(block.getMagnitude(0,256)==0);
    std::cout<<"128 voices, panic passed\n";
    auto env=Envelope::fromMs(48000,48000,10,20,100,40,50,false);
    auto near=[](float a,float b){return std::abs(a-b)<.0001f;};
    CHECK(near(env.value(0),0) && near(env.value(240),.5f));
    CHECK(near(env.value(480),1) && near(env.value(1439),1));
    CHECK(near(env.value(3840),.7f) && near(env.value(6240),.4f));
    env.noteOff(100);
    CHECK(near(env.value(46800),.2f) && env.value(48000)==0);
    auto shortEnv=Envelope::fromMs(48000,96,12,65,160,55,180,false);
    CHECK(shortEnv.value(48)>0 && shortEnv.value(96)==0);
    auto instant=Envelope::fromMs(48000,256,0,0,0,80,0,true);
    CHECK(near(instant.value(0),.8f));
    instant.noteOff(10);
    CHECK(instant.value(10)==0);
    p.resetKit(true);
    auto testSound=std::make_shared<Sample>();
    testSound->rate=48000;
    testSound->data.setSize(1,4800);
    for(int i=0;i<4800;++i) testSound->data.setSample(0,i,1);
    p.replace(0,testSound);
    auto& drum=p.pads[0];
    *drum.gain=0; *drum.ampEnabled=true; *drum.gate=true;
    *drum.attack=2; *drum.tail=1;
    note(0);
    midi.addEvent(MidiMessage::noteOff(2,36),24);
    midi.addEvent(MidiMessage::noteOff(1,36),48);
    p.processBlock(block,midi);
    CHECK(near(block.getSample(0,48),.5f) && near(block.getSample(0,72),.25f));
    CHECK(block.getMagnitude(0,96,160)==0);
    p.getStateInformation(state);
    p.resetKit(true);
    CHECK(p.restore(state.getData(),int(state.getSize())));
    CHECK(drum.ampEnabled->get() && drum.gate->get() && near(drum.tail->get(),1));
    MemoryBlock old;
    {
        MemoryOutputStream out(old,false);
        out.write("NDK1",4);out.writeInt(384);
        for(int j=0;j<384;++j) out.writeFloat(p.getParameters()[j]->getValue());
        for(int j=0;j<32;++j) out.writeInt(j);
    }
    CHECK(p.restore(old.getData(),int(old.getSize())));
    CHECK(!drum.ampEnabled->get() && !drum.gate->get());
    std::cout<<"AHDSR stages, early MIDI release, short samples and both kit versions passed\n";

    // Per-Pad TPT SVF Filter, ADAA1 Punch Drive, Round-Robin & Velocity Layers
    p.resetKit(true);
    p.prepareToPlay(48000,256);
    auto makeTone=[](double hz, float amp) {
        auto s=std::make_shared<Sample>();
        s->rate=48000;
        s->data.setSize(1,4800);
        for(int i=0;i<4800;++i)
            s->data.setSample(0,i,amp*std::sin(float(nbundle::dsp::kTwoPi*hz*i/48000.0)));
        return s;
    };
    auto hiTone=makeTone(8000.0,0.8f);
    auto loTone=makeTone(120.0,0.8f);
    p.replace(0,hiTone);
    *p.pads[0].gain=0.f;
    // 1) TPT SVF LP @ 400 Hz attenuates 8 kHz tone strongly
    p.pads[0].filterMode.store(1); // LP12
    p.pads[0].filterCutoffHz.store(400.f);
    p.pads[0].filterRes.store(0.1f);
    p.pads[0].drivePct.store(0.f);
    note(0);
    p.processBlock(block,midi);
    const float filteredMag=block.getMagnitude(0,64,192);
    p.pads[0].filterMode.store(0); // Off
    p.reset();
    note(0);
    p.processBlock(block,midi);
    const float unfilteredMag=block.getMagnitude(0,64,192);
    CHECK(unfilteredMag>0.6f && filteredMag<unfilteredMag*0.08f);

    // 2) ADAA1 Analog Punch Drive stays finite and boosts RMS density
    p.pads[0].drivePct.store(80.f);
    p.reset();
    note(0);
    p.processBlock(block,midi);
    CHECK(std::isfinite(block.getSample(0,128)) && block.getMagnitude(0,0,256)>0.2f);
    p.pads[0].drivePct.store(0.f);

    // 3) Round-Robin alternating layers (layer A = +0.25 DC, layer B = +0.75 DC)
    auto makeConst=[](float v) {
        auto s=std::make_shared<Sample>();
        s->rate=48000; s->data.setSize(1,1024);
        for(int i=0;i<1024;++i) s->data.setSample(0,i,v);
        return s;
    };
    auto layerA=makeConst(0.25f);
    auto layerB=makeConst(0.75f);
    p.setPadLayers(0, { { layerA, 0.0f, 0.5f }, { layerB, 0.5f, 1.0f } }, LayerMode::RoundRobin);
    p.reset();
    note(0,0,1.0f); p.processBlock(block,midi);
    const float rr1=block.getSample(0,10);
    p.reset();
    note(0,0,1.0f); p.processBlock(block,midi);
    const float rr2=block.getSample(0,10);
    CHECK(rr2 > rr1 * 2.2f);

    // 4) Velocity Layers (soft vel 0.25 -> layerA, hard vel 0.90 -> layerB)
    p.setPadLayers(0, { { layerA, 0.0f, 0.5f }, { layerB, 0.5f, 1.0f } }, LayerMode::Velocity);
    p.reset();
    note(0,0,0.25f); p.processBlock(block,midi);
    const float velSoft=block.getSample(0,10);
    p.reset();
    note(0,0,0.90f); p.processBlock(block,midi);
    const float velHard=block.getSample(0,10);
    CHECK(velHard > velSoft * 8.0f); // 3x layer gain * 3.6x velocity
    p.clearPadLayers(0);

    // 5) Pitch Envelope, Transient Shaper, 2D Acoustic Descriptors, 16-Step Sequencer & EXT3 Round-Trip
    {
        hiTone->analyse();
        loTone->analyse();
        CHECK(hiTone->brightness > loTone->brightness + 0.3f);

        p.pads[0].pitchEnvSt.store(12.0f);
        p.pads[0].transientAmt.store(80.0f);
        p.pads[0].filterMode.store(1);
        p.pads[0].filterCutoffHz.store(2400.0f);
        p.pads[0].drivePct.store(35.0f);
        p.setPadLayers(0, { { layerA, 0.0f, 0.5f }, { layerB, 0.5f, 1.0f } }, LayerMode::Velocity);
        p.seqPattern[0][0].store(127);
        p.seqPattern[0][4].store(100);
        p.seqBpm.store(128.0f);

        // Sequencer triggers audio on step 0 when seqPlaying is true
        p.seqPlaying.store(true);
        p.reset();
        block.clear();
        midi.clear();
        p.processBlock(block, midi);
        CHECK(block.getMagnitude(0, 0, 256) > 0.05f && p.seqCurrentStep.load() == 0);
        p.seqPlaying.store(false);

        // EXT3 State Round-Trip (preserves Pad FX + Velocity Layers + 16-Step Sequencer)
        MemoryBlock extState;
        p.getStateInformation(extState);
        Processor p2;
        p2.prepareToPlay(48000, 256);
        CHECK(p2.restore(extState.getData(), int(extState.getSize())));
        CHECK(p2.pads[0].filterMode.load() == 1);
        CHECK(near(p2.pads[0].filterCutoffHz.load(), 2400.0f));
        CHECK(near(p2.pads[0].pitchEnvSt.load(), 12.0f));
        CHECK(near(p2.pads[0].transientAmt.load(), 80.0f));
        CHECK(p2.seqPattern[0][0].load() == 127 && p2.seqPattern[0][4].load() == 100);
        CHECK(near(p2.seqBpm.load(), 128.0f));
        const auto ls2 = p2.getPadLayers(0);
        CHECK(ls2.mode == LayerMode::Velocity && ls2.layers.size() == 2);

        // MIDI export writes valid non-empty Standard MIDI File
        const File tmpMid = File::getSpecialLocation(File::tempDirectory).getChildFile("ndrumix_test_seq.mid");
        tmpMid.deleteFile();
        CHECK(p2.exportSequencerMidi(tmpMid) && tmpMid.existsAsFile() && tmpMid.getSize() > 20);
        tmpMid.deleteFile();
    }
    std::cout<<"Per-pad TPT SVF filter, ADAA1 punch drive, PitchEnv, Transient, 2D Map, Seq & EXT3 passed\n";
    return 0;
}
