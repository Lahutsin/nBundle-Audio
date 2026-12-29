#include "FactoryKit.h"

namespace drumix {
const Kit& factoryKit() {
    static const Kit sounds=[] {
        Kit result;
        for(int i=0;i<count;++i) result[i]=makeDrum(i);
        return result;
    }();
    return sounds;
}
void Sample::analyse() {
    int n=data.getNumSamples();
    for(size_t i=0;i<peaks.size();++i) {
        int a=int(i*n/peaks.size()), b=int((i+1)*n/peaks.size());
        peaks[i]=data.getMagnitude(a,std::max(1,b-a));
    }
    // Acoustic 2D Map descriptors: brightness (spectral ZCR/slope) & decayNorm (energy centroid)
    if(n>4 && data.getNumChannels()>0) {
        const float* x=data.getReadPointer(0);
        int zc=0;
        double eSum=0.0, tSum=0.0;
        const int evalN=std::min(n, std::max(512, rate)); // first 1 s
        for(int i=1;i<evalN;++i) {
            if((x[i]>=0.f) != (x[i-1]>=0.f)) ++zc;
            const double e=double(x[i])*double(x[i]);
            eSum+=e;
            tSum+=e*(double(i)/double(std::max(1,rate)));
        }
        const float zcrHz=float(zc)*0.5f*float(rate)/float(std::max(1,evalN));
        brightness=std::clamp(std::log2(std::max(40.f,zcrHz)/40.f)/7.5f, 0.03f, 0.97f);
        const float centroidSec=(eSum>1.0e-12)?float(tSum/eSum):0.05f;
        decayNorm=std::clamp(std::sqrt(std::max(0.0f,centroidSec)/0.45f), 0.04f, 0.96f);
    } else {
        brightness=0.5f; decayNorm=0.5f;
    }
}
namespace {
inline float evalHermite4(float ym1, float y0, float y1, float y2, float t) noexcept {
    const float c0 = y0;
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}
}
void Pad::prepare(double sr) {
    padRate = std::max(8000.0, sr);
    smCoeff = float(std::exp(-1.0 / (0.005 * padRate))); // 5 ms smooth per-pad gain/pan
    trFastA = float(1.0 - std::exp(-1.0 / (0.0012 * padRate)));
    trSlowA = float(1.0 - std::exp(-1.0 / (0.022 * padRate)));
    trFast = trSlow = 0.f;
    smInit = false;
    svfL.reset(); svfR.reset();
    punchL.reset(); punchR.reset();
}
void Pad::fade(double sr) {
    const int chokeSamples = std::max(16, int(std::lround(std::max(8000.0, sr) * 0.001))); // 1.0 ms (48 @ 48k)
    for(auto& v:voices) if(v.left && !v.release) { v.release=chokeSamples; v.releaseTotal=chokeSamples; }
}
Envelope Pad::envelope(double rate,int length) const {
    return Envelope::fromMs(rate,length,attack->get(),hold->get(),fall->get(),sustain->get(),tail->get(),gate->get());
}
void Pad::trigger(const Sample& sample,float velocity,double sr,int key) {
    auto& v=*std::min_element(voices.begin(),voices.end(),[](auto& a,auto& b){return a.left<b.left;});
    int n=sample.data.getNumSamples();
    int begin=jlimit(0,n-1,int(n*.01f*start->get()));
    if(start->get()>=end->get()) return;
    int finish=jlimit(begin+1,n,int(n*end->get()/100.f));
    double step=sample.rate/sr*std::exp2(pitch->get()/12.);
    v.sample=&sample;
    v.pos=reverse->get()?finish-1:begin;
    v.step=reverse->get()?-step:step;
    v.length=v.left=int(std::ceil((finish-begin)/step));
    v.endFade=std::max(16,int(std::lround(std::max(8000.0,sr)*0.0006667))); // 0.67 ms (32 @ 48k)
    v.key=key;
    v.env=ampEnabled->get()?envelope(sr,v.length):Envelope{0,0,0,0,v.length,1,false};
    v.level=velocity;
    v.velocity=velocity;
    lastVoiceVelocity=velocity;
    v.multiplier=std::exp(-8*(1-decay->get()*.01f)/v.length);
    v.release=0;
    v.releaseTotal=std::max(16,int(std::lround(std::max(8000.0,sr)*0.001)));
    v.aaL=0.f; v.aaR=0.f;
    // Gentle pitch-up anti-aliasing 1-pole LPF (bypassed at unity/downward pitch for bit-exact transient fidelity)
    v.useAa=(step>1.02);
    if(v.useAa) {
        const double fc=std::clamp(0.42*sr/step, 1200.0, 0.45*sr);
        v.aaAlpha=float(1.0-std::exp(-nbundle::dsp::kTwoPi*fc/sr));
    } else {
        v.aaAlpha=1.f;
    }
    latest=int(&v-voices.data());
    ++flash;
}
void Pad::render(const Sample& fallbackSample,AudioBuffer<float>& output,int offset,int frames) {
    auto* l=output.getWritePointer(0,offset);
    auto* r=output.getWritePointer(1,offset);
    const float volume=Decibels::decibelsToGain(gain->get(),-60.f);
    const float balance=pan->get();
    const float tgtGl=volume*std::min(100.f,100.f-balance)/100.f;
    const float tgtGr=volume*std::min(100.f,100.f+balance)/100.f;
    if(!smInit) { smGl=tgtGl; smGr=tgtGr; smInit=true; }

    // Configure per-pad 64-bit TPT SVF Filter & ADAA1 Analog Punch Drive (bypassed when off -> 0 overhead)
    const int fMode = std::clamp(filterMode.load(std::memory_order_relaxed), 0, 3);
    const float driveAmt = std::clamp(drivePct.load(std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f);
    if(fMode > 0) {
        const double baseCut = std::clamp(double(filterCutoffHz.load(std::memory_order_relaxed)), 20.0, padRate * 0.46);
        const double velMod = std::clamp(double(velToFilter.load(std::memory_order_relaxed)), 0.0, 1.0);
        const double velScale = std::pow(2.0, velMod * 3.0 * (double(lastVoiceVelocity) - 0.5));
        const double effCut = std::clamp(baseCut * velScale, 20.0, padRate * 0.46);
        const double res01 = std::clamp(double(filterRes.load(std::memory_order_relaxed)), 0.0, 0.92);
        const double q = 0.70710678 / std::max(0.08, 1.0 - res01);
        if(fMode == 1)      { svfL.setLowpass(padRate, effCut, q);  svfR.setLowpass(padRate, effCut, q); }
        else if(fMode == 2) { svfL.setHighpass(padRate, effCut, q); svfR.setHighpass(padRate, effCut, q); }
        else                { svfL.setBandpass(padRate, effCut, q); svfR.setBandpass(padRate, effCut, q); }
    }
    const double driveGain = 1.0 + double(driveAmt) * 5.0;
    const double driveComp = (driveAmt > 1.0e-4f) ? (1.0 / std::tanh(driveGain * 0.65) * 0.65) : 1.0;
    const float pEnvSt = std::clamp(pitchEnvSt.load(std::memory_order_relaxed), -24.0f, 24.0f);
    const bool usePitchEnv = (std::abs(pEnvSt) > 0.05f);
    const double pEnvDecaySamples = std::max(64.0, 0.028 * padRate);
    const float trAmt = std::clamp(transientAmt.load(std::memory_order_relaxed) * 0.01f, -1.0f, 1.0f);
    const bool useTransient = (std::abs(trAmt) > 0.01f);

    for(int j=0;j<frames;++j) {
        smGl=tgtGl+smCoeff*(smGl-tgtGl);
        smGr=tgtGr+smCoeff*(smGr-tgtGr);
        float sumL=0.f, sumR=0.f;
        for(auto& v:voices) {
            if(v.left<=0) continue;
            const int age=v.length-v.left;
            if(age>=v.env.off+v.env.release) {v.left=0;continue;}
            const Sample& vs = (v.sample != nullptr) ? *v.sample : fallbackSample;
            const int last=vs.data.getNumSamples()-1;
            const auto* a=vs.data.getReadPointer(0);
            const auto* b=vs.data.getReadPointer(vs.data.getNumChannels()-1);
            // Clamped 4-point Hermite cubic interpolation (eliminates frac overshoot bug)
            const double clampedPos=std::clamp(v.pos,0.0,double(last));
            const double fl=std::floor(clampedPos);
            const int i0=jlimit(0,last,int(fl));
            const int im1=std::max(0,i0-1);
            const int i1=std::min(last,i0+1);
            const int i2=std::min(last,i0+2);
            const float frac=float(std::clamp(clampedPos-fl,0.0,1.0));
            float sL=evalHermite4(a[im1],a[i0],a[i1],a[i2],frac);
            float sR=evalHermite4(b[im1],b[i0],b[i1],b[i2],frac);
            if(v.useAa) {
                v.aaL+=v.aaAlpha*(sL-v.aaL);
                v.aaR+=v.aaAlpha*(sR-v.aaR);
                sL=v.aaL;
                sR=v.aaR;
            }
            float amp=v.level*v.env.value(age)*std::min(1.f,float(v.left)/float(std::max(1,v.endFade)));
            if(v.release) amp*=float(v.release)/float(std::max(1,v.releaseTotal));
            sumL+=amp*sL;
            sumR+=amp*sR;
            double stepNow = v.step;
            if(usePitchEnv) {
                const double envVal = std::exp(-double(age) / pEnvDecaySamples);
                stepNow *= std::exp2(double(pEnvSt) * envVal / 12.0);
            }
            v.pos+=stepNow;
            v.level*=v.multiplier;
            --v.left;
            if(v.release && !--v.release) v.left=0;
        }
        double pL = double(sumL);
        double pR = double(sumR);
        if(useTransient) {
            const float envIn = std::max(std::abs(sumL), std::abs(sumR));
            trFast += trFastA * (envIn - trFast);
            trSlow += trSlowA * (envIn - trSlow);
            const float diff = std::clamp((trFast - trSlow) * 6.0f, 0.0f, 1.5f);
            const double trGain = (trAmt >= 0.0f)
                ? (1.0 + double(trAmt) * double(diff) * 1.4)
                : std::max(0.25, 1.0 + double(trAmt) * double(diff) * 0.75);
            pL *= trGain;
            pR *= trGain;
        }
        if(fMode > 0) {
            pL = svfL.process(pL);
            pR = svfR.process(pR);
        }
        if(driveAmt > 1.0e-4f) {
            pL = punchL.process(pL * driveGain, 0.08 * double(driveAmt)) * driveComp;
            pR = punchR.process(pR * driveGain, 0.08 * double(driveAmt)) * driveComp;
        }
        l[j]+=smGl*float(pL);
        r[j]+=smGr*float(pR);
    }
    if(latest>=0) {
        auto& active=voices[latest];
        playhead=active.left?1-float(active.left)/active.length:-1;
        gateOff=active.left && active.env.gated?float(active.env.off)/active.length:1.f;
    }
}

AudioProcessor::BusesProperties Processor::outputs() {
    BusesProperties buses;
    for(int i=0;i<count;++i)
        buses.addBus(false,"Out "+String(i+1),AudioChannelSet::stereo(),i==0);
    return buses;
}
bool Processor::isBusesLayoutSupported(const BusesLayout& layout) const {
    if(!layout.inputBuses.isEmpty() || layout.outputBuses.size()!=count || layout.getMainOutputChannelSet()!=AudioChannelSet::stereo()) return false;
    for(auto& set:layout.outputBuses) if(!set.isDisabled() && set!=AudioChannelSet::stereo()) return false;
    return true;
}
Processor::Processor():AudioProcessor(outputs()),ownedKit(std::make_shared<Kit>(factoryKit())) {
    activeKitPtr.store(ownedKit.get(),std::memory_order_release);
    for(int i=0;i<count;++i) {
        auto& pad=pads[i];
        auto prefix="Pad "+String(i+1)+" ";
        auto add=[&](auto*& p,auto* value) {addParameter(value); p=value;};
        auto key=[i](String name) {return ParameterID{"pad"+String(i+1)+"_"+name,1};};
        add(pad.gain,new AudioParameterFloat(key("gain"),prefix+"Gain",{-60,12,.1f},-6));
        add(pad.pan,new AudioParameterFloat(key("pan"),prefix+"Pan",{-100,100,1},0));
        add(pad.pitch,new AudioParameterFloat(key("pitch"),prefix+"Tune",{-24,24,.1f},0));
        add(pad.decay,new AudioParameterFloat(key("decay"),prefix+"Tail",{0,100,1},100));
        add(pad.start,new AudioParameterFloat(key("start"),prefix+"Start",{0,99.9f,.1f},0));
        add(pad.end,new AudioParameterFloat(key("end"),prefix+"End",{.1f,100,.1f},100));
        add(pad.mute,new AudioParameterBool(key("mute"),prefix+"Mute",false));
        add(pad.solo,new AudioParameterBool(key("solo"),prefix+"Solo",false));
        add(pad.reverse,new AudioParameterBool(key("reverse"),prefix+"Reverse",false));
        add(pad.output,new AudioParameterInt(key("out"),prefix+"Output",1,32,1));
        add(pad.choke,new AudioParameterInt(key("choke"),prefix+"Choke",0,8,(i==2 || i==3 || i==10)?1:0));
    }
    // Append parameters so existing host automation keeps its indexes.
    for(int i=0;i<count;++i) {
        auto& pad=pads[i];
        auto prefix="Pad "+String(i+1)+" ";
        auto key=[i](String name){return ParameterID{"pad"+String(i+1)+"_"+name,1};};
        auto time=[&](String id,float initial) {
            auto* param=new AudioParameterFloat(key(id),prefix+id,NormalisableRange<float>(0,5000,.1f,.32f),initial);
            addParameter(param);
            return param;
        };
        pad.attack=time("Attack",0);
        pad.hold=time("Hold",65);
        pad.fall=time("Decay",160);
        addParameter(pad.sustain=new AudioParameterFloat(key("Sustain"),prefix+"Sustain",{0,100,.1f},55));
        pad.tail=time("Release",180);
        addParameter(pad.ampEnabled=new AudioParameterBool(key("Amp"),prefix+"Amp envelope",false));
        addParameter(pad.gate=new AudioParameterBool(key("Gate"),prefix+"Gate",false));
    }
    loadBrowserSettings();
}
Processor::~Processor() {
    std::lock_guard<std::mutex> lock(stateMutex);
    activeKitPtr.store(nullptr,std::memory_order_release);
    activeLayersPtr.store(nullptr,std::memory_order_release);
    activeListenPtr.store(nullptr,std::memory_order_release);
    retiredKits.clear();
    retiredLayers.clear();
    retiredListens.clear();
}
void Processor::pruneRetiredLocked() {
    const uint64_t ep=audioEpoch.load(std::memory_order_acquire);
    retiredKits.erase(std::remove_if(retiredKits.begin(),retiredKits.end(),
        [ep](const RetiredKit& r){return ep>=r.retiredEpoch+2;}),retiredKits.end());
    retiredLayers.erase(std::remove_if(retiredLayers.begin(),retiredLayers.end(),
        [ep](const RetiredLayers& r){return ep>=r.retiredEpoch+2;}),retiredLayers.end());
    retiredListens.erase(std::remove_if(retiredListens.begin(),retiredListens.end(),
        [ep](const RetiredSound& r){return ep>=r.retiredEpoch+2;}),retiredListens.end());
}
void Processor::publishKitLocked(std::shared_ptr<const Kit> next) {
    const uint64_t ep=audioEpoch.load(std::memory_order_acquire);
    if(ownedKit) retiredKits.push_back({ownedKit,ep});
    ownedKit=std::move(next);
    activeKitPtr.store(ownedKit.get(),std::memory_order_release);
    pruneRetiredLocked();
}
void Processor::publishLayersLocked(std::shared_ptr<const LayerBank> next) {
    const uint64_t ep=audioEpoch.load(std::memory_order_acquire);
    if(ownedLayers) retiredLayers.push_back({ownedLayers,ep});
    ownedLayers=std::move(next);
    activeLayersPtr.store(ownedLayers.get(),std::memory_order_release);
    pruneRetiredLocked();
}
void Processor::loadBrowserSettings() {
    auto xml=XmlDocument::parse(browserSettings);
    if(!xml || !xml->hasTagName("browser")) return;
    auto path=xml->getStringAttribute("folder");
    if(path.isNotEmpty()) {
        File dir(path);
        browserFolder=dir.isDirectory()?dir:File();
    } else browserFolder=File();
    if(xml->hasAttribute("previewDb"))
        previewDb=jlimit(-60.f,12.f,float(xml->getDoubleAttribute("previewDb",-6.0)));
}
void Processor::saveBrowserSettings() const {
    auto xml=std::make_unique<XmlElement>("browser");
    xml->setAttribute("folder",browserFolder.isDirectory()?browserFolder.getFullPathName():String());
    xml->setAttribute("previewDb",double(previewDb.load()));
    browserSettings.getParentDirectory().createDirectory();
    xml->writeTo(browserSettings);
}
double Processor::getTailLengthSeconds() const {return 48;}
void Processor::prepareToPlay(double sr,int) {
    rate=sr;
    previewGain.reset(sr,.01);
    for(auto& p:pads) p.prepare(sr);
    for(auto& g:guards) g.prepare(sr);
    reset();
}
void Processor::reset() {
    for(auto& pad:pads) pad.silence();
    audition=0;
    previewOff=0;
}
Sound Processor::sound(int i) {
    std::lock_guard<std::mutex> lock(stateMutex);
    return ownedKit?(*ownedKit)[i]:Sound{};
}
void Processor::replace(int i,Sound sample) {
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto next=std::make_shared<Kit>(ownedKit?*ownedKit:Kit{});
        (*next)[i]=std::move(sample);
        publishKitLocked(std::move(next));
        pendingPadSilenceMask.fetch_or(uint32_t(1)<<i,std::memory_order_release);
    }
    ++revision;
}
void Processor::setPadLayers(int padIndex, std::vector<PadLayer> layers, LayerMode mode) {
    if(!isPositiveAndBelow(padIndex,count)) return;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto next=std::make_shared<LayerBank>(ownedLayers?*ownedLayers:LayerBank{});
        (*next)[size_t(padIndex)].mode=mode;
        (*next)[size_t(padIndex)].layers=std::move(layers);
        publishLayersLocked(std::move(next));
        pendingPadSilenceMask.fetch_or(uint32_t(1)<<padIndex,std::memory_order_release);
    }
    ++revision;
}
void Processor::clearPadLayers(int padIndex) {
    setPadLayers(padIndex, {}, LayerMode::Single);
}
PadLayerSet Processor::getPadLayers(int padIndex) const {
    if(!isPositiveAndBelow(padIndex,count)) return {};
    std::lock_guard<std::mutex> lock(stateMutex);
    return ownedLayers ? (*ownedLayers)[size_t(padIndex)] : PadLayerSet{};
}
bool Processor::exportSequencerMidi(const File& file) const {
    MidiFile mf;
    constexpr int tpq = 480;
    mf.setTicksPerQuarterNote(tpq);
    MidiMessageSequence seq;
    const double bpm = std::clamp(double(seqBpm.load(std::memory_order_relaxed)), 40.0, 240.0);
    seq.addEvent(MidiMessage::tempoMetaEvent(int(std::lround(60000000.0 / bpm))), 0.0);
    const double stepTicks = tpq * 0.25; // 16th note
    for(int step=0; step<kSeqSteps; ++step) {
        const double t0 = step * stepTicks;
        for(int p=0; p<count; ++p) {
            const uint8_t vel = seqPattern[size_t(p)][size_t(step)].load(std::memory_order_relaxed);
            if(vel > 0) {
                seq.addEvent(MidiMessage::noteOn(10, firstNote + p, vel), t0);
                seq.addEvent(MidiMessage::noteOff(10, firstNote + p), t0 + stepTicks * 0.8);
            }
        }
    }
    seq.updateMatchedPairs();
    mf.addTrack(seq);
    FileOutputStream out(file);
    if(!out.openedOk()) return false;
    out.setPosition(0);
    out.truncate();
    return mf.writeTo(out);
}
void Processor::resetKit(bool factory) {
    auto next=std::make_shared<Kit>(factory?factoryKit():Kit{});
    for(auto* p:getParameters()) p->setValueNotifyingHost(p->getDefaultValue());
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        publishKitLocked(std::move(next));
        pendingFullReset.store(true,std::memory_order_release);
    }
    ++revision;
}
void Processor::routeSeparate() {
    for(int i=0;i<count;++i) *pads[i].output=i+1;
}
Sound Processor::readSample(const File& file) {
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(file));
    if(!reader || reader->numChannels<1 || reader->numChannels>2 ||
       !(reader->sampleRate>=8000 && reader->sampleRate<=192000) ||
       reader->lengthInSamples<1 || reader->lengthInSamples>reader->sampleRate*12) return {};
    auto sample=std::make_shared<Sample>();
    sample->name=file.getFileNameWithoutExtension().substring(0,100);
    sample->rate=roundToInt(reader->sampleRate);
    sample->data.setSize(int(reader->numChannels),int(reader->lengthInSamples));
    if(!reader->read(&sample->data,0,sample->data.getNumSamples(),0,true,true)) return {};
    for(int c=0;c<sample->data.getNumChannels();++c) for(int j=0;j<sample->data.getNumSamples();++j) {
        float x=sample->data.getSample(c,j);
        if(!std::isfinite(x) || std::abs(x)>64) return {};
    }
    sample->analyse();
    return sample;
}
void Processor::releaseKey(int key) {
    for(auto& p:pads) for(auto& v:p.voices)
        if(v.left && v.key==key) v.env.noteOff(v.length-v.left);
}
void Processor::hit(const Kit& curKit,const LayerBank* layersBank,int i,float velocity,int key) {
    auto& pad=pads[i];
    const Sample* chosen = curKit[i].get();
    if(layersBank != nullptr) {
        const auto& lset = (*layersBank)[size_t(i)];
        if(!lset.layers.empty() && lset.mode != LayerMode::Single) {
            if(lset.mode == LayerMode::RoundRobin) {
                const int n = int(lset.layers.size());
                const auto& cand = lset.layers[size_t(pad.rrCursor % n)];
                pad.rrCursor = (pad.rrCursor + 1) % n;
                if(cand.sample) chosen = cand.sample.get();
            } else if(lset.mode == LayerMode::Velocity) {
                for(const auto& cand : lset.layers) {
                    if(cand.sample && velocity >= cand.velMin && velocity <= cand.velMax) {
                        chosen = cand.sample.get();
                        break;
                    }
                }
            }
        }
    }
    if(!chosen) return;
    auto group=pad.choke->get();
    if(group) for(auto& other:pads) if(other.choke->get()==group) other.fade(rate);
    pad.trigger(*chosen,velocity,rate,key);
    lastHit=i;
}
void Processor::mix(const Kit& curKit,AudioBuffer<float>& output,int start,int frames,bool solo) {
    if(frames<=0) return;
    for(int i=0;i<count;++i) {
        auto& pad=pads[i];
        if(!curKit[i]) continue;
        if(pad.mute->get() || (solo && !pad.solo->get())) {pad.silence();continue;}
        if(std::none_of(pad.voices.begin(),pad.voices.end(),[](auto& v){return v.left>0;})) continue;
        int bus=pad.output->get()-1;
        auto dest=getBusBuffer(output,false,enabled(bus)?bus:0);
        pad.render(*curKit[i],dest,start,frames);
    }
}
void Processor::listen(Sound next) {
    std::lock_guard<std::mutex> lock(stateMutex);
    const uint64_t ep=audioEpoch.load(std::memory_order_acquire);
    if(ownedListen) retiredListens.push_back({ownedListen,ep});
    ownedListen=std::move(next);
    activeListenPtr.store(ownedListen.get(),std::memory_order_release);
    listenGen.fetch_add(1,std::memory_order_release);
    listenPosition=ownedListen?0.f:-1.f;
    pruneRetiredLocked();
}
void Processor::mixListen(AudioBuffer<float>& output) {
    if(listenPosition.load()<0 || isNonRealtime()) return;
    const uint64_t gen=listenGen.load(std::memory_order_acquire);
    const Sample* sample=activeListenPtr.load(std::memory_order_acquire);
    if(!sample) { listenPosition=-1.f; return; }
    if(gen!=audioListenGen) {
        audioListenGen=gen;
        listenCursor=0.0;
    }
    const float gain=Decibels::decibelsToGain(previewDb.load(),-60.f);
    if(listenCursor==0) previewGain.setCurrentAndTargetValue(gain);
    else previewGain.setTargetValue(gain);
    const auto& data=sample->data;
    const int size=data.getNumSamples();
    const int last=size-1;
    const double step=sample->rate/rate;
    const auto* a=data.getReadPointer(0);
    const auto* b=data.getReadPointer(data.getNumChannels()-1);
    const double fadeSamples=std::max(16.0,rate*0.00067)*step;
    for(int j=0;j<output.getNumSamples() && listenCursor<size;++j) {
        const double cl=std::clamp(listenCursor,0.0,double(last));
        const double fl=std::floor(cl);
        const int i0=jlimit(0,last,int(fl));
        const int im1=std::max(0,i0-1);
        const int i1=std::min(last,i0+1);
        const int i2=std::min(last,i0+2);
        const float f=float(std::clamp(cl-fl,0.0,1.0));
        const float level=previewGain.getNextValue()*std::min(1.f,float((size-listenCursor)/fadeSamples));
        output.addSample(0,j,level*evalHermite4(a[im1],a[i0],a[i1],a[i2],f));
        output.addSample(1,j,level*evalHermite4(b[im1],b[i0],b[i1],b[i2],f));
        listenCursor+=step;
    }
    listenPosition=listenCursor<size?float(listenCursor/size):-1.f;
}
void Processor::processBlock(AudioBuffer<float>& output,MidiBuffer& midi) {
    ScopedNoDenormals noDenormals;
    output.clear();
    // Lock-free atomic snapshot read: NEVER blocks, NEVER silences audio, NEVER drops MIDI hits!
    const Kit* curKitPtr=activeKitPtr.load(std::memory_order_acquire);
    if(!curKitPtr) {
        midi.clear();
        audioEpoch.fetch_add(1,std::memory_order_release);
        return;
    }
    const Kit& curKit=*curKitPtr;
    const LayerBank* curLayersPtr=activeLayersPtr.load(std::memory_order_acquire);

    if(pendingFullReset.exchange(false,std::memory_order_acq_rel)) reset();
    if(uint32_t silMask=pendingPadSilenceMask.exchange(0,std::memory_order_acq_rel)) {
        for(int i=0;i<count;++i) if(silMask & (uint32_t(1)<<i)) pads[i].silence();
    }
    if(panic.exchange(false)) {reset();listenPosition=-1;seqPlaying.store(false,std::memory_order_relaxed);seqCurrentStep.store(-1,std::memory_order_relaxed);}
    bool solo=std::any_of(pads.begin(),pads.end(),[](auto& p){return p.solo->get();});
    auto pending=audition.exchange(0);
    for(int i=0;i<count;++i) if(pending & (uint32_t(1)<<i)) hit(curKit,curLayersPtr,i,1,-1-i);
    auto up=previewOff.exchange(0);
    for(int i=0;i<count;++i) if(up & (uint32_t(1)<<i)) releaseKey(-1-i);

    // Built-in 16-Step Pattern Sequencer (injects sample-accurate triggers into local MidiBuffer)
    if(seqPlaying.load(std::memory_order_relaxed)) {
        double bpm = std::clamp(double(seqBpm.load(std::memory_order_relaxed)), 40.0, 240.0);
        if(auto* ph = getPlayHead()) {
            if(auto pos = ph->getPosition()) {
                if(auto hb = pos->getBpm()) if(*hb >= 30.0 && *hb <= 300.0) bpm = *hb;
            }
        }
        const double stepSamples = std::max(64.0, (60.0 / bpm) * 0.25 * rate);
        const int numSamples = output.getNumSamples();
        for(int s=0; s<numSamples; ++s) {
            const int stepIdx = int(std::floor(seqSampleCursor / stepSamples)) % kSeqSteps;
            if(stepIdx != seqLastStep) {
                seqLastStep = stepIdx;
                seqCurrentStep.store(stepIdx, std::memory_order_relaxed);
                for(int p=0; p<count; ++p) {
                    const uint8_t vel = seqPattern[size_t(p)][size_t(stepIdx)].load(std::memory_order_relaxed);
                    if(vel > 0)
                        midi.addEvent(MidiMessage::noteOn(10, firstNote + p, vel), s);
                }
            }
            seqSampleCursor += 1.0;
            if(seqSampleCursor >= stepSamples * double(kSeqSteps))
                seqSampleCursor -= stepSamples * double(kSeqSteps);
        }
    } else if(seqLastStep != -1) {
        seqLastStep = -1;
        seqSampleCursor = 0.0;
        seqCurrentStep.store(-1, std::memory_order_relaxed);
    }
    int cursor=0;
    for(auto event:midi) {
        if(event.numBytes!=3) continue;
        auto msg=event.getMessage();
        if(!msg.isNoteOn() && !msg.isNoteOff() && !msg.isAllNotesOff() && !msg.isAllSoundOff()) continue;
        int position=jlimit(cursor,output.getNumSamples(),event.samplePosition);
        mix(curKit,output,cursor,position-cursor,solo);
        cursor=position;
        if(msg.isAllNotesOff() || msg.isAllSoundOff()) {reset();continue;}
        const int key=msg.getChannel()*128+msg.getNoteNumber();
        if(msg.isNoteOff()) {releaseKey(key);continue;}
        int index=msg.getNoteNumber()-firstNote;
        if(isPositiveAndBelow(index,count)) hit(curKit,curLayersPtr,index,msg.getFloatVelocity(),key);
    }
    mix(curKit,output,cursor,output.getNumSamples()-cursor,solo);
    mixListen(output);
    midi.clear();
    float pkL=0.f, pkR=0.f;
    for(int i=0;i<count;++i) if(enabled(i)) {
        auto bus=getBusBuffer(output,false,i);
        guards[i].process(bus);
        if(bus.getNumChannels()>=2 && bus.getNumSamples()>0) {
            pkL=std::max(pkL,bus.getMagnitude(0,0,bus.getNumSamples()));
            pkR=std::max(pkR,bus.getMagnitude(1,0,bus.getNumSamples()));
        }
    }
    outPeakDbL.store(float(nbundle::dsp::linToDb(pkL)),std::memory_order_relaxed);
    outPeakDbR.store(float(nbundle::dsp::linToDb(pkR)),std::memory_order_relaxed);
    audioEpoch.fetch_add(1,std::memory_order_release);
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {return new drumix::Processor();}

namespace drumix {
// Portable kit v1. Built-in sounds use indices. Imported audio travels with the kit.
void Processor::getStateInformation(MemoryBlock& data) {
    Kit snapshot;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if(ownedKit) snapshot=*ownedKit;
    }
    MemoryOutputStream out(data,false);
    out.write("NDK2",4);
    // Preserve the original 12-field pad records, including their MIDI slot.
    out.writeInt(getParameters().size()+count);
    int index=0;
    for(auto* p:getParameters()) {
        out.writeFloat(p->getValue());
        ++index;
        if(index<=11*count && index%11==0) out.writeFloat((firstNote+index/11-1)/127.f);
    }
    for(auto& s:snapshot) {
        out.writeInt(s?s->factory:-2);
        if(!s || s->factory>=0) continue;
        out.writeString(s->name);
        out.writeInt(s->rate);
        out.writeInt(s->data.getNumChannels());
        out.writeInt(s->data.getNumSamples());
        for(int c=0;c<s->data.getNumChannels();++c)
            for(int j=0;j<s->data.getNumSamples();++j) out.writeFloat(s->data.getSample(c,j));
    }
    // Optional EXT3 trailing chunk: Per-Pad FX + Velocity/RR Layers + 16-Step Sequencer
    LayerBank layerSnap;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if(ownedLayers) layerSnap = *ownedLayers;
    }
    out.write("EXT3",4);
    out.writeFloat(seqBpm.load(std::memory_order_relaxed));
    for(int i=0;i<count;++i) {
        const auto& p=pads[size_t(i)];
        out.writeInt(p.filterMode.load(std::memory_order_relaxed));
        out.writeFloat(p.filterCutoffHz.load(std::memory_order_relaxed));
        out.writeFloat(p.filterRes.load(std::memory_order_relaxed));
        out.writeFloat(p.velToFilter.load(std::memory_order_relaxed));
        out.writeFloat(p.drivePct.load(std::memory_order_relaxed));
        out.writeFloat(p.pitchEnvSt.load(std::memory_order_relaxed));
        out.writeFloat(p.transientAmt.load(std::memory_order_relaxed));
        for(int s=0;s<kSeqSteps;++s)
            out.writeByte(char(seqPattern[size_t(i)][size_t(s)].load(std::memory_order_relaxed)));
        const auto& lset = layerSnap[size_t(i)];
        out.writeInt(int(lset.mode));
        const int nLayers = std::min(8, int(lset.layers.size()));
        out.writeInt(nLayers);
        for(int li=0;li<nLayers;++li) {
            const auto& ly = lset.layers[size_t(li)];
            out.writeFloat(ly.velMin);
            out.writeFloat(ly.velMax);
            const auto& ls = ly.sample;
            out.writeInt(ls?ls->factory:-2);
            if(!ls || ls->factory>=0) continue;
            out.writeString(ls->name);
            out.writeInt(ls->rate);
            out.writeInt(ls->data.getNumChannels());
            out.writeInt(ls->data.getNumSamples());
            for(int c=0;c<ls->data.getNumChannels();++c)
                for(int j=0;j<ls->data.getNumSamples();++j) out.writeFloat(ls->data.getSample(c,j));
        }
    }
}
bool Processor::restore(const void* ptr,int size) {
    if(!ptr || size<8) return false;
    bool legacy=std::memcmp(ptr,"NDK1",4)==0;
    if(!legacy && std::memcmp(ptr,"NDK2",4)) return false;
    MemoryInputStream in(ptr,size,false);
    in.skipNextBytes(4);
    int n=legacy?count*12:getParameters().size()+count;
    if(in.readInt()!=n) return false;
    std::vector<float> values(n);
    for(auto& value:values) {
        value=in.readFloat();
        if(!(value>=0 && value<=1)) return false;
    }
    Kit next;
    for(auto& s:next) {
        if(in.getNumBytesRemaining()<4) return false;
        int id=in.readInt();
        if(id==-2) continue;
        if(id>=0 && id<count) {s=factoryKit()[id];continue;}
        if(id!=-1) return false;
        auto sample=std::make_shared<Sample>();
        char name[405]{};
        int len=0;
        while(len<404 && !in.isExhausted() && (name[len]=in.readByte())!=0) ++len;
        if(len>=404 || !CharPointer_UTF8::isValidString(name,len) || in.getNumBytesRemaining()<12) return false;
        sample->name=String::fromUTF8(name,len);
        sample->rate=in.readInt();
        int channels=in.readInt(), frames=in.readInt();
        if(sample->rate<8000 || sample->rate>192000 || channels<1 || channels>2 ||
           frames<1 || frames>sample->rate*12 || in.getNumBytesRemaining()<int64(frames)*channels*4) return false;
        sample->data.setSize(channels,frames);
        for(int c=0;c<channels;++c) for(int i=0;i<frames;++i) {
            float value=in.readFloat();
            if(!std::isfinite(value) || std::abs(value)>64) return false;
            sample->data.setSample(c,i,value);
        }
        sample->analyse();
        s=sample;
    }
    LayerBank restoredLayers;
    bool hasExt3 = false;
    if(!in.isExhausted()) {
        if(in.getNumBytesRemaining()<4) return false;
        char tag[4]{};
        in.read(tag,4);
        if(std::memcmp(tag,"EXT3",4)!=0) return false;
        hasExt3 = true;
        if(in.getNumBytesRemaining()<4) return false;
        const float bpm = in.readFloat();
        seqBpm.store(std::clamp(bpm,40.f,240.f),std::memory_order_relaxed);
        for(int pi=0;pi<count;++pi) {
            if(in.getNumBytesRemaining()<28+kSeqSteps+8) return false;
            auto& p=pads[size_t(pi)];
            p.filterMode.store(std::clamp(in.readInt(),0,3),std::memory_order_relaxed);
            p.filterCutoffHz.store(std::clamp(in.readFloat(),20.f,20000.f),std::memory_order_relaxed);
            p.filterRes.store(std::clamp(in.readFloat(),0.f,0.92f),std::memory_order_relaxed);
            p.velToFilter.store(std::clamp(in.readFloat(),0.f,1.f),std::memory_order_relaxed);
            p.drivePct.store(std::clamp(in.readFloat(),0.f,100.f),std::memory_order_relaxed);
            p.pitchEnvSt.store(std::clamp(in.readFloat(),-24.f,24.f),std::memory_order_relaxed);
            p.transientAmt.store(std::clamp(in.readFloat(),-100.f,100.f),std::memory_order_relaxed);
            for(int st=0;st<kSeqSteps;++st)
                seqPattern[size_t(pi)][size_t(st)].store(uint8_t(in.readByte()),std::memory_order_relaxed);
            const int lmode = std::clamp(in.readInt(),0,2);
            const int nLayers = std::clamp(in.readInt(),0,8);
            restoredLayers[size_t(pi)].mode = static_cast<LayerMode>(lmode);
            for(int li=0;li<nLayers;++li) {
                if(in.getNumBytesRemaining()<12) return false;
                PadLayer ly;
                ly.velMin = std::clamp(in.readFloat(),0.f,1.f);
                ly.velMax = std::clamp(in.readFloat(),0.f,1.f);
                const int id = in.readInt();
                if(id>=0 && id<count) ly.sample = factoryKit()[size_t(id)];
                else if(id==-1) {
                    auto sample=std::make_shared<Sample>();
                    char name[405]{};
                    int len=0;
                    while(len<404 && !in.isExhausted() && (name[len]=in.readByte())!=0) ++len;
                    if(len>=404 || !CharPointer_UTF8::isValidString(name,len) || in.getNumBytesRemaining()<12) return false;
                    sample->name=String::fromUTF8(name,len);
                    sample->rate=in.readInt();
                    int channels=in.readInt(), frames=in.readInt();
                    if(sample->rate<8000 || sample->rate>192000 || channels<1 || channels>2 ||
                       frames<1 || frames>sample->rate*12 || in.getNumBytesRemaining()<int64(frames)*channels*4) return false;
                    sample->data.setSize(channels,frames);
                    for(int c=0;c<channels;++c) for(int k=0;k<frames;++k) {
                        float value=in.readFloat();
                        if(!std::isfinite(value) || std::abs(value)>64) return false;
                        sample->data.setSample(c,k,value);
                    }
                    sample->analyse();
                    ly.sample=sample;
                }
                if(ly.sample) restoredLayers[size_t(pi)].layers.push_back(std::move(ly));
            }
        }
        if(!in.isExhausted()) return false;
    } else {
        for(int pi=0;pi<count;++pi) {
            auto& p=pads[size_t(pi)];
            p.filterMode.store(0,std::memory_order_relaxed);
            p.filterCutoffHz.store(18000.f,std::memory_order_relaxed);
            p.filterRes.store(0.15f,std::memory_order_relaxed);
            p.velToFilter.store(0.f,std::memory_order_relaxed);
            p.drivePct.store(0.f,std::memory_order_relaxed);
            p.pitchEnvSt.store(0.f,std::memory_order_relaxed);
            p.transientAmt.store(0.f,std::memory_order_relaxed);
            for(int st=0;st<kSeqSteps;++st)
                seqPattern[size_t(pi)][size_t(st)].store(0,std::memory_order_relaxed);
        }
    }
    int i=0;
    for(auto* p:getParameters()) {
        if(i<count*12 && i%12==11) ++i; // Ignore old custom MIDI assignments.
        p->setValueNotifyingHost(i<n?values[i]:p->getDefaultValue());
        ++i;
    }
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        publishKitLocked(std::make_shared<Kit>(std::move(next)));
        publishLayersLocked(std::make_shared<LayerBank>(hasExt3 ? std::move(restoredLayers) : LayerBank{}));
        pendingFullReset.store(true,std::memory_order_release);
    }
    ++revision;
    return true;
}
}
