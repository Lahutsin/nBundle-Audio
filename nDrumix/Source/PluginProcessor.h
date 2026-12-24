#pragma once
#include <mutex>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "NBundleDsp.h"
#include "Envelope.h"

namespace drumix {
using namespace juce;
constexpr int count=32, polyphony=4, firstNote=36;
struct Sample {
    String name;
    int rate=44100, factory=-1;
    AudioBuffer<float> data;
    std::array<float,320> peaks{};
    void analyse();
};
using Sound=std::shared_ptr<const Sample>;
using Kit=std::array<Sound,count>;
const Kit& factoryKit();
struct Pad {
    AudioParameterFloat *gain, *pan, *pitch, *decay, *start, *end;
    AudioParameterFloat *attack,*hold,*fall,*sustain,*tail;
    AudioParameterBool *ampEnabled,*gate;
    Envelope envelope(double rate,int length) const;
    AudioParameterBool *mute, *solo, *reverse;
    AudioParameterInt *output, *choke;
    std::atomic<int> flash{0};
    std::atomic<float> playhead{-1},gateOff{1};
    int latest=-1;
    struct Voice {
        double pos=0, step=1;
        int left=0, length=0, release=0, releaseTotal=48, endFade=32;
        Envelope env;
        int key=-1;
        float level=0, multiplier=1;
        float aaL=0, aaR=0, aaAlpha=1;
        bool useAa=false;
    };
    std::array<Voice,polyphony> voices{};
    float smGl=0.5f, smGr=0.5f, smCoeff=0.995f;
    bool smInit=false;
    double padRate=44100;
    void prepare(double sr);
    void silence() { voices={}; latest=-1; playhead=-1; gateOff=1; smInit=false; }
    void fade(double sr);
    void trigger(const Sample&,float velocity,double rate,int key);
    void render(const Sample&,AudioBuffer<float>&,int offset,int frames);
};

class Processor final : public AudioProcessor {
public:
    Processor();
    ~Processor() override;
    std::array<Pad,count> pads;
    std::atomic<int> lastHit{-1};
    std::atomic<unsigned> revision{0};
    std::atomic<bool> panic{false};
    std::atomic<uint32_t> audition{0},previewOff{0};
    std::atomic<float> outPeakDbL{-60.f}, outPeakDbR{-60.f};
    void preview(int i) { audition.fetch_or(uint32_t(1)<<i); }
    // Browser audio never occupies a pad or enters kit state.
    File browserFolder;
    File browserSettings=File::getSpecialLocation(File::userApplicationDataDirectory)
        .getChildFile("Application Support/nBundle Audio/nDrumix/browser.xml");
    std::atomic<float> previewDb{-6.f};
    void loadBrowserSettings();
    void saveBrowserSettings() const;
    void listen(Sound);
    std::atomic<float> listenPosition{-1};
    Sound sound(int);
    void replace(int,Sound);
    void resetKit(bool factory);
    static Sound readSample(const File&);
    bool restore(const void*,int);
    void routeSeparate();
    bool enabled(int bus) const {return getChannelCountOfBus(false,bus)==2;}
    void prepareToPlay(double,int) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(AudioBuffer<float>&,MidiBuffer&) override;
    const String getName() const override {return "nDrumix";}
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override {return true;}
    bool producesMidi() const override {return false;}
    bool hasEditor() const override {return true;}
    AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override {return {};}
    void changeProgramName(int,const String&) override {}
    void getStateInformation(MemoryBlock&) override;
    void setStateInformation(const void* ptr,int size) override { restore(ptr,size); }
private:
    static BusesProperties outputs();
    // Lock-free atomic snapshot swap for Kit & Preview Sample (zero SpinLock / zero audio-thread deallocation)
    struct RetiredKit { std::shared_ptr<const Kit> kit; uint64_t retiredEpoch=0; };
    struct RetiredSound { Sound sound; uint64_t retiredEpoch=0; };
    mutable std::mutex stateMutex; // Message/GUI thread ONLY — never acquired on the audio thread
    std::shared_ptr<const Kit> ownedKit;
    std::vector<RetiredKit> retiredKits;
    std::atomic<const Kit*> activeKitPtr{nullptr};
    std::atomic<uint64_t> audioEpoch{0};
    std::atomic<uint32_t> pendingPadSilenceMask{0};
    std::atomic<bool> pendingFullReset{false};

    Sound ownedListen;
    std::vector<RetiredSound> retiredListens;
    std::atomic<const Sample*> activeListenPtr{nullptr};
    std::atomic<uint64_t> listenGen{0};
    uint64_t audioListenGen{0};
    double listenCursor=0;
    SmoothedValue<float> previewGain;
    void publishKitLocked(std::shared_ptr<const Kit> next);
    void pruneRetiredLocked();
    void mixListen(AudioBuffer<float>&);
    double rate=44100;
    std::array<nbundle::dsp::OutputSafetyGuard,count> guards;
    void hit(const Kit&,int,float,int key=-1);
    void releaseKey(int key);
    void mix(const Kit&,AudioBuffer<float>&,int,int,bool);
};
}
