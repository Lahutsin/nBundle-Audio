#pragma once
#include <array>
#include "EnvelopeView.h"
#include "SampleBrowser.h"
#include "NBundleLookAndFeel.h"
namespace drumix {
struct Tile final : Component, DragAndDropTarget {
    std::function<void(int)> drop;
    bool isInterestedInDragSource(const SourceDetails& d) override {return d.description.isInt();}
    void itemDragEnter(const SourceDetails&) override {hover=true;repaint();}
    void itemDragExit(const SourceDetails&) override {hover=false;repaint();}
    void itemDropped(const SourceDetails& d) override {hover=false;repaint();drop(int(d.description));}
    std::function<void()> play, lift;
    void mouseUp(const MouseEvent& e) override {if(!e.mods.isPopupMenu()) lift();}
    Sound sound;
    int index=0,output=1;
    bool selected=false,muted=false,solo=false,hover=false;
    float glow=0;
    void paint(Graphics&) override;
    void mouseDown(const MouseEvent& e) override;
};

// Flagship stereo OUT peak meter (Obsidian & Champagne Gold LEDs, 1.4s peak hold, clickable clip reset)
class OutputMeter final : public Component, public SettableTooltipClient {
public:
    OutputMeter() {
        setMouseCursor(MouseCursor::PointingHandCursor);
        setTooltip("Stereo master output peak meter (click to reset peak hold & clip)");
    }
    void resetPeaks() {
        peakL=peakR=-60.f; holdL=holdR=0.f; maxDb=-60.f; clipped=false; wasIdle=false;
        repaint();
    }
    void mouseDown(const MouseEvent&) override { resetPeaks(); }
    void setLevels(float dbL, float dbR) {
        const double nowMs=Time::getMillisecondCounterHiRes();
        const float dtSec=(lastMs>0.0)?float(std::clamp((nowMs-lastMs)*0.001,0.001,0.25)):(1.f/30.f);
        lastMs=nowMs;
        const float decay=18.f*dtSec;
        curL=dbL; curR=dbR;
        auto upd=[dtSec,decay](float& pk,float& hold,float cur) {
            if(cur>=pk) { pk=cur; hold=1.4f; }
            else if(hold>0.f) hold=std::max(0.f,hold-dtSec);
            else pk=std::max(cur,pk-decay);
        };
        upd(peakL,holdL,dbL); upd(peakR,holdR,dbR);
        const float curMax=std::max(dbL,dbR);
        if(curMax>maxDb) maxDb=curMax;
        if(curMax>=-0.05f) clipped=true;
        const bool idle=!clipped && curL<=-59.5f && curR<=-59.5f && peakL<=-59.5f && peakR<=-59.5f;
        if(idle && wasIdle) return;
        wasIdle=idle;
        repaint();
    }
    void paint(Graphics& g) override {
        using namespace nbundle::theme;
        const auto b=getLocalBounds().toFloat();
        g.setGradientFill(ColourGradient(kCardTop,b.getX(),b.getY(),kCardBg,b.getX(),b.getBottom(),false));
        g.fillRoundedRectangle(b,5.f);
        g.setColour(clipped?kRedAlert.withAlpha(0.85f):kCardBorder);
        g.drawRoundedRectangle(b.reduced(0.5f),5.f,clipped?1.3f:1.f);

        auto dbToNorm=[](float db) {
            const float c=std::clamp(db,-60.f,3.f);
            return c>=-18.f?(0.45f+((c+18.f)/21.f)*0.55f):(((c+60.f)/42.f)*0.45f);
        };
        auto drawBar=[&](Rectangle<float> r,float lvl,float pk) {
            constexpr int segs=20;
            const float sw=r.getWidth()/float(segs);
            const float ln=dbToNorm(lvl), pn=dbToNorm(pk);
            const int pkSeg=(pk>-59.f)?std::clamp(int(std::floor(pn*float(segs-1))),0,segs-1):-1;
            for(int i=0;i<segs;++i) {
                const float sn=float(i)/float(segs-1);
                Colour col=kEmerald;
                if(sn>=0.88f) col=kRedAlert;
                else if(sn>=0.70f) col=kGold;
                const bool isPk=(i==pkSeg);
                const bool lit=(lvl>-59.5f && ln>=sn) || isPk;
                g.setColour(isPk?col.brighter(0.25f):(lit?col:col.withAlpha(0.11f)));
                g.fillRoundedRectangle(r.getX()+float(i)*sw+0.5f,r.getY(),std::max(1.5f,sw-1.2f),r.getHeight(),1.f);
            }
        };
        const auto bars=Rectangle<float>(b.getX()+6.f,b.getY()+6.f,std::max(20.f,b.getWidth()-56.f),b.getHeight()-12.f);
        const float bh=(bars.getHeight()-3.f)*0.5f;
        drawBar({bars.getX(),bars.getY(),bars.getWidth(),bh},curL,peakL);
        drawBar({bars.getX(),bars.getY()+bh+3.f,bars.getWidth(),bh},curR,peakR);

        const auto pill=Rectangle<float>(bars.getRight()+5.f,b.getY()+5.f,40.f,b.getHeight()-10.f);
        g.setColour(clipped?kRedAlert.withAlpha(0.22f):kSurfaceWell);
        g.fillRoundedRectangle(pill,3.f);
        g.setColour(clipped?kRedAlert.withAlpha(0.85f):kCardBorder);
        g.drawRoundedRectangle(pill,3.f,0.8f);
        const String txt=(maxDb<=-59.5f)?"-inf":((maxDb>0.05f?"+":"")+String(maxDb,1));
        g.setFont(makeMonoFont(9.2f,true));
        g.setColour(clipped?kRedAlert.brighter(0.25f):(maxDb>-3.f?kGold:kTextMuted));
        g.drawFittedText(txt,pill.toNearestInt(),Justification::centred,1);
    }
private:
    float curL=-60.f,curR=-60.f,peakL=-60.f,peakR=-60.f,holdL=0.f,holdR=0.f,maxDb=-60.f;
    double lastMs=0.0;
    bool clipped=false,wasIdle=false;
};

class Editor final : public AudioProcessorEditor, public FileDragAndDropTarget, public DragAndDropContainer, private Timer {
public:
    explicit Editor(Processor&);
    ~Editor() override;
    void paint(Graphics&) override;
    void mouseDown(const MouseEvent&) override;
    void mouseDrag(const MouseEvent&) override;
    void mouseUp(const MouseEvent&) override;
    bool isInterestedInFileDrag(const StringArray&) override;
    void fileDragMove(const StringArray&,int,int) override;
    void fileDragExit(const StringArray&) override;
    void filesDropped(const StringArray&,int,int) override;
private:
    Processor& proc;
    nbundle::LookAndFeel lookAndFeel;
    TooltipWindow tooltipWindow{this,500};
    static constexpr int sidebar=312;
    static constexpr std::array<float,4> kScales{0.75f,0.85f,1.0f,1.15f};
    static constexpr std::array<const char*,4> kScaleLabels{"75%","85%","100%","115%"};
    int scaleIndex=2;
    SampleBrowser browser;
    OutputMeter outputMeter;
    std::array<Tile,count> tiles;
    int selected=0,seen[count]{};
    unsigned revision=~0u;
    TextButton open{"Open kit"},save{"Save kit"},factory{"Init"},separate{"Split 1-32"},stop{"Stop"},scaleBtn{"100%"};
    TextButton load{"Load sound"},clear{"Clear"},mute{"Mute"},solo{"Solo"},reverse{"Reverse"};
    EnvelopeView graph;
    TextButton tabEnvBtn{"AMP ENV"}, tabFxBtn{"PAD FX"}, tabLayersSeqBtn{"LAYERS / SEQ"};
    int lowerTab=0; // 0=Amp Env, 1=Pad FX, 2=Layers & 16-Step Sequencer
    TextButton amp{"Amp Env"},gate{"Gate"};
    Slider knobs[11];

    // Tab 1: Per-Pad FX Strip (TPT SVF Filter, ADAA1 Drive, Pitch Env, Transient)
    std::array<TextButton,4> fltModeBtns;
    TextButton velToFltBtn{"VEL -> FLT"};
    Slider fxKnobs[5]; // Cutoff, Res, Drive, Pitch Env, Transient

    // Tab 2: Velocity/RR Layers & 16-Step Pattern Sequencer
    std::array<TextButton,3> layerModeBtns;
    TextButton addLayerBtn{"ADD LAYERS..."}, clearLayersBtn{"CLEAR"};
    TextButton seqPlayBtn{"PLAY"}, seqBpmDownBtn{"-"}, seqBpmUpBtn{"+"}, seqClearBtn{"CLR"}, seqExportMidiBtn{"MIDI"};
    std::array<TextButton,Processor::kSeqSteps> seqStepBtns;
    int lastSeqStep=-1;

    std::array<float,7> previousEnv{};
    ComboBox output,choke;
    String status;
    std::unique_ptr<FileChooser> chooser;
    std::unique_ptr<SliderParameterAttachment> knobLinks[11];
    std::unique_ptr<ButtonParameterAttachment> buttons[5];
    std::unique_ptr<ComboBoxParameterAttachment> boxes[2];
    ThreadPool pool{1};
    bool loading=false;
    RangedAudioParameter* trim=nullptr;
    float previousStart=-1,previousEnd=-1;
    int previousActive=-1;
    void applyUiScale(int newScaleIndex,bool persist=true);
    void setLowerTab(int tab);
    void refreshPadFxAndLayersUi();
    void addLayersDialog();
    void exportMidiDialog();
    void select(int);
    void timerCallback() override;
    void importFiles(StringArray,int);
    void browse(int);
    void kitDialog(bool);
    void message(const String& text) {status=text;repaint(sidebar+20,54,820,28);}
    int tileAt(int,int) const;
};
}
