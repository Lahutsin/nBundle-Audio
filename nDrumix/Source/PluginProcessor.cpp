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
}
void Pad::fade() {
    for(auto& v:voices) if(v.left && !v.release) v.release=48;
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
    v.pos=reverse->get()?finish-1:begin;
    v.step=reverse->get()?-step:step;
    v.length=v.left=int(std::ceil((finish-begin)/step));
    v.key=key;
    v.env=ampEnabled->get()?envelope(sr,v.length):Envelope{0,0,0,0,v.length,1,false};
    v.level=velocity;
    v.multiplier=std::exp(-8*(1-decay->get()*.01f)/v.length);
    v.release=0;
    latest=int(&v-voices.data());
    ++flash;
}
void Pad::render(const Sample& sample,AudioBuffer<float>& output,int offset,int frames) {
    auto* l=output.getWritePointer(0,offset);
    auto* r=output.getWritePointer(1,offset);
    auto* a=sample.data.getReadPointer(0);
    auto* b=sample.data.getReadPointer(sample.data.getNumChannels()-1);
    float volume=Decibels::decibelsToGain(gain->get(),-60.f);
    const float balance=pan->get();
    float gl=volume*std::min(100.f,100.f-balance)/100.f;
    float gr=volume*std::min(100.f,100.f+balance)/100.f;
    int last=sample.data.getNumSamples()-1;
    for(auto& v:voices) {
        for(int j=0;j<frames && v.left>0;++j) {
            int i=jlimit(0,last,int(v.pos)), next=std::min(i+1,last);
            float frac=float(v.pos-i);
            int age=v.length-v.left;
            if(age>=v.env.off+v.env.release) {v.left=0;break;}
            float amp=v.level*v.env.value(age)*std::min(1.f,v.left/32.f);
            if(v.release) amp*=v.release/48.f;
            l[j]+=gl*amp*(a[i]+frac*(a[next]-a[i]));
            r[j]+=gr*amp*(b[i]+frac*(b[next]-b[i]));
            v.pos+=v.step;
            v.level*=v.multiplier;
            --v.left;
            if(v.release && !--v.release) v.left=0;
        }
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
Processor::Processor():AudioProcessor(outputs()),kit(factoryKit()) {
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
    for(auto& g:guards) g.prepare(sr);
    reset();
}
void Processor::reset() {
    for(auto& pad:pads) pad.silence();
    audition=0;
    previewOff=0;
}
Sound Processor::sound(int i) {
    const SpinLock::ScopedLockType guard(kitLock);
    return kit[i];
}
void Processor::replace(int i,Sound sample) {
    {
        const SpinLock::ScopedLockType guard(kitLock);
        kit[i].swap(sample);
        pads[i].silence();
    }
    ++revision;
}
void Processor::resetKit(bool factory) {
    Kit next=factory?factoryKit():Kit{};
    for(auto* p:getParameters()) p->setValueNotifyingHost(p->getDefaultValue());
    {
        const SpinLock::ScopedLockType guard(kitLock);
        kit.swap(next);
        reset();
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
void Processor::hit(int i,float velocity,int key) {
    if(!kit[i]) return;
    auto& pad=pads[i];
    auto group=pad.choke->get();
    if(group) for(auto& other:pads) if(other.choke->get()==group) other.fade();
    pad.trigger(*kit[i],velocity,rate,key);
    lastHit=i;
}
void Processor::mix(AudioBuffer<float>& output,int start,int frames,bool solo) {
    if(frames<=0) return;
    for(int i=0;i<count;++i) {
        auto& pad=pads[i];
        if(!kit[i]) continue;
        if(pad.mute->get() || (solo && !pad.solo->get())) {pad.silence();continue;}
        if(std::none_of(pad.voices.begin(),pad.voices.end(),[](auto& v){return v.left>0;})) continue;
        int bus=pad.output->get()-1;
        auto dest=getBusBuffer(output,false,enabled(bus)?bus:0);
        pad.render(*kit[i],dest,start,frames);
    }
}
void Processor::listen(Sound next) {
    const SpinLock::ScopedLockType guard(listenLock);
    listening.swap(next);
    listenCursor=0;
    listenPosition=listening?0.f:-1.f;
}
void Processor::mixListen(AudioBuffer<float>& output) {
    if(listenPosition.load()<0 || isNonRealtime()) return;
    const SpinLock::ScopedTryLockType guard(listenLock);
    if(!guard.isLocked() || !listening) return;
    const float gain=Decibels::decibelsToGain(previewDb.load(),-60.f);
    if(listenCursor==0) previewGain.setCurrentAndTargetValue(gain);
    else previewGain.setTargetValue(gain);
    const auto& data=listening->data;
    const int size=data.getNumSamples();
    const double step=listening->rate/rate;
    const auto* a=data.getReadPointer(0);
    const auto* b=data.getReadPointer(data.getNumChannels()-1);
    for(int j=0;j<output.getNumSamples() && listenCursor<size;++j) {
        const int i=int(listenCursor),next=std::min(size-1,i+1);
        const float f=float(listenCursor-i);
        const float level=previewGain.getNextValue()*std::min(1.f,float((size-listenCursor)/(32*step)));
        output.addSample(0,j,level*(a[i]+f*(a[next]-a[i])));
        output.addSample(1,j,level*(b[i]+f*(b[next]-b[i])));
        listenCursor+=step;
    }
    listenPosition=listenCursor<size?float(listenCursor/size):-1.f;
}
void Processor::processBlock(AudioBuffer<float>& output,MidiBuffer& midi) {
    ScopedNoDenormals noDenormals;
    output.clear();
    const SpinLock::ScopedTryLockType guard(kitLock);
    if(!guard.isLocked()) {midi.clear();return;}
    if(panic.exchange(false)) {reset();listenPosition=-1;}
    bool solo=std::any_of(pads.begin(),pads.end(),[](auto& p){return p.solo->get();});
    auto pending=audition.exchange(0);
    for(int i=0;i<count;++i) if(pending & (uint32_t(1)<<i)) hit(i,1,-1-i);
    auto up=previewOff.exchange(0);
    for(int i=0;i<count;++i) if(up & (uint32_t(1)<<i)) releaseKey(-1-i);
    int cursor=0;
    for(auto event:midi) {
        if(event.numBytes!=3) continue;
        auto msg=event.getMessage();
        if(!msg.isNoteOn() && !msg.isNoteOff() && !msg.isAllNotesOff() && !msg.isAllSoundOff()) continue;
        int position=jlimit(cursor,output.getNumSamples(),event.samplePosition);
        mix(output,cursor,position-cursor,solo);
        cursor=position;
        if(msg.isAllNotesOff() || msg.isAllSoundOff()) {reset();continue;}
        const int key=msg.getChannel()*128+msg.getNoteNumber();
        if(msg.isNoteOff()) {releaseKey(key);continue;}
        int index=msg.getNoteNumber()-firstNote;
        if(isPositiveAndBelow(index,count)) hit(index,msg.getFloatVelocity(),key);
    }
    mix(output,cursor,output.getNumSamples()-cursor,solo);
    mixListen(output);
    midi.clear();
    for(int i=0;i<count;++i) if(enabled(i)) {
        auto bus=getBusBuffer(output,false,i);
        guards[i].process(bus);
    }
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {return new drumix::Processor();}

namespace drumix {
// Portable kit v1. Built-in sounds use indices. Imported audio travels with the kit.
void Processor::getStateInformation(MemoryBlock& data) {
    Kit snapshot;
    {
        const SpinLock::ScopedLockType guard(kitLock);
        snapshot=kit;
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
    if(!in.isExhausted()) return false;
    int i=0;
    for(auto* p:getParameters()) {
        if(i<count*12 && i%12==11) ++i; // Ignore old custom MIDI assignments.
        p->setValueNotifyingHost(i<n?values[i]:p->getDefaultValue());
        ++i;
    }
    {
        const SpinLock::ScopedLockType guard(kitLock);
        kit.swap(next);
        reset();
    }
    ++revision;
    return true;
}
}
