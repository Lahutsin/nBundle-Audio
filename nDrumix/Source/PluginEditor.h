#pragma once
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
    LookAndFeel_V4 skin;
    static constexpr int sidebar=312;
    SampleBrowser browser;
    std::array<Tile,count> tiles;
    int selected=0,seen[count]{};
    unsigned revision=~0u;
    TextButton open{"Open kit"},save{"Save kit"},factory{"Init"},separate{"Split 1-32"},stop{"Stop"};
    TextButton load{"Load sound"},clear{"Clear"},mute{"Mute"},solo{"Solo"},reverse{"Reverse"};
    nbundle::LookAndFeel dialSkin;
    EnvelopeView graph;
    TextButton amp{"Amp Env"},gate{"Gate"};
    Slider knobs[11];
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
    void select(int);
    void timerCallback() override;
    void importFiles(StringArray,int);
    void browse(int);
    void kitDialog(bool);
    void message(const String& text) {status=text;repaint();}
    int tileAt(int,int) const;
};
}
