#pragma once

#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundlePresetDisplay.h"
#include "NBundlePresetBrowser.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

namespace n1080
{

// Single unified typography + machined hardware LookAndFeel for the entire n1080 plugin
class N1080LookAndFeel : public juce::LookAndFeel_V4
{
public:
    N1080LookAndFeel();

    static juce::Font uiFont(float size, bool bold = false);
    static juce::Font lcdFont(float size);

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    juce::Font getComboBoxFont(juce::ComboBox&) override { return uiFont(11.5f, false); }
    juce::Font getPopupMenuFont() override { return uiFont(12.0f, false); }
    juce::Font getLabelFont(juce::Label& l) override { return uiFont(std::clamp(l.getFont().getHeight(), 9.0f, 12.0f), true); }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu, const juce::String& text,
                           const juce::String& shortcutKeyText, const juce::Drawable* icon,
                           const juce::Colour* textColour) override;
};

// Shared rack-ear renderer used by both top 2U synth module & bottom 2U programmer bay
void drawRackEarStrip(juce::Graphics& g, juce::Rectangle<float> ear, bool isLeft);

// Tactile JV-1080 hardware push-button with top-slit red/amber LED and recessed bevel
class HardwareButton : public juce::Component
{
public:
    HardwareButton(const juce::String& labelText, bool hasLed = true,
                   juce::Colour ledColour = juce::Colour(0xffff3828),
                   bool isAccent = false);

    void setLedState(bool on) noexcept;
    void setPrimaryText(const juce::String& t);
    void setTopLegend(const juce::String& t);
    void setBottomLegend(const juce::String& t);
    void setLegendHighlight(bool topBright, bool bottomBright) noexcept;

    std::function<void()> onClick;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

private:
    juce::String label_;
    juce::String topLegend_;
    juce::String bottomLegend_;
    bool hasLed_ { true };
    bool ledOn_ { false };
    bool isAccent_ { false };
    bool hovered_ { false };
    bool pressed_ { false };
    bool topBright_ { false };
    bool bottomBright_ { true };
    juce::Colour ledColour_;
};

// Large iconic recessed JV-1080 VALUE jog dial with rotating finger dimple
class ValueJogDial : public juce::Component
{
public:
    std::function<void(int)> onStep;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override;

private:
    float angleRad_ { -0.8f };
    float dragAccum_ { 0.0f };
    int lastDragY_ { 0 };
    int lastDragX_ { 0 };
};

// Fluted VOLUME (PUSH: PREVIEW) rotary knob with integrated click-to-preview
class VolumePreviewKnob : public juce::Component
{
public:
    explicit VolumePreviewKnob(juce::AudioProcessorValueTreeState& apvts);

    std::function<void()> onPreviewClick;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override;

private:
    juce::AudioProcessorValueTreeState& apvts_;
    float dragStartVal_ { 0.85f };
    int dragStartY_ { 0 };
    bool dragged_ { false };
    bool pushing_ { false };
};

// Authentic 40x2 backlit yellow-green dot-matrix JV-1080 LCD
class BacklitLcd40x2 : public juce::Component
{
public:
    void setSnapshot(const PanelSnapshot& s);
    void paint(juce::Graphics& g) override;

private:
    PanelSnapshot snap_;
};

// Playable 5-octave velocity-sensitive studio keyboard framed in matching rack cheeks
class VirtualKeyboardStrip : public juce::Component
{
public:
    std::function<void(int, int)> onNoteOn;
    std::function<void(int)> onNoteOff;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    static constexpr int kStartNote = 36; // C2
    static constexpr int kNumKeys   = 61; // C2..C7
    static constexpr float kSidePad = 28.0f;
    int heldNote_ { -1 };

    juce::Rectangle<float> keyBedBounds() const noexcept;
    int hitTestNote(juce::Point<int> pt, int& outVelocity) const;
    static bool isBlackKey(int note) noexcept;
};

// Matching 2U Hardware Programmer Bay (Extended Editor) synchronized 1-to-1 with the LCD
class DeepEditorDrawer : public juce::Component
{
public:
    explicit DeepEditorDrawer(N1080AudioProcessor& proc);

    void refreshFromState(const PanelSnapshot& snap, const PatchData& patch);
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    N1080AudioProcessor& proc_;
    PanelSnapshot snap_;
    PatchData patch_;
    bool syncing_ { false };

    juce::ComboBox waveBox_, srcSlotBox_, filterBox_, struct12Box_, boost12Box_, efxBox_, revTypeBox_;
    juce::Slider sCutoff_, sReso_, sEnvDepth_, sLevel_, sPan_, sCoarse_, sFine_;
    juce::Slider sAtt_, sDec_, sSus_, sRel_, sFxmDepth_, sEfxMix_, sChoLvl_, sRevLvl_;
    juce::Slider sEfxP1_, sEfxP2_, sEfxP3_, sEfxP4_;
    juce::TextButton fxmBtn_ { "FXM" };
    std::array<juce::TextButton, 4> toneTabs_;

    void styleSlider(juce::Slider& s, double minV, double maxV, double step = 1.0,
                     juce::Colour accent = nbundle::theme::kGold);
    void drawStructureDiagram(juce::Graphics& g, juce::Rectangle<float> area, int structure, int booster) const;
    void drawEnvelopePlot(juce::Graphics& g, juce::Rectangle<float> area, const JVEnvelope& env,
                          juce::Colour col, const juce::String& title) const;
};

class N1080AudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit N1080AudioProcessorEditor(N1080AudioProcessor&);
    ~N1080AudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    void setDrawerStates(bool deepOpen, bool keysOpen);
    void openPresetBrowserOverlay();
    void closePresetBrowserOverlay();
    nbundle::PresetBrowser& getPresetBrowser() noexcept { return *presetBrowser_; }

private:
    static constexpr int kBaseW = 980;
    static constexpr int kTopBarH = 38;
    static constexpr int kRackH = 314;
    static constexpr int kDeepH = 266;
    static constexpr int kKeysH = 76;

    N1080LookAndFeel lnf_;
    N1080AudioProcessor& proc_;
    PanelSnapshot lastSnap_;
    float meterL_ { 0.0f }, meterR_ { 0.0f };
    int midiLedHold_ { 0 };
    juce::String currentUserPresetPath_;

    // Top slim utility strip controls (with nBundle < [PresetDisplay] > controls!)
    juce::TextButton prevPresetBtn_ { "<" };
    nbundle::PresetDisplay presetDisplay_;
    juce::TextButton nextPresetBtn_ { ">" };
    juce::TextButton abBtn_ { "SLOT A" };
    juce::TextButton chipBtn_ { "XP-32k" };
    juce::TextButton importBtn_ { "ROM/SYX" };
    juce::TextButton deepEditBtn_ { "DEEP EDIT" };
    juce::TextButton keysBtn_ { "KEYS" };
    juce::ComboBox scaleBox_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    std::unique_ptr<nbundle::PresetBrowser> presetBrowser_;

    // Exact 2U Hardware Faceplate controls
    std::unique_ptr<BacklitLcd40x2> lcd_;
    std::unique_ptr<ValueJogDial> valueDial_;
    std::unique_ptr<VolumePreviewKnob> volumeKnob_;
    std::array<std::unique_ptr<HardwareButton>, static_cast<size_t>(PanelButton::Count)> hwButtons_;

    // Optional Drawers
    std::unique_ptr<DeepEditorDrawer> deepDrawer_;
    std::unique_ptr<VirtualKeyboardStrip> keysDrawer_;

    // Card slot click zones
    juce::Rectangle<int> dataCardRect_, pcmCardRect_, phonesJackRect_;

    void timerCallback() override;
    void updateWindowDimensions();
    void updatePresetDisplay();
    void stepPreset(int delta);
    void setupPresetBrowser();
    void saveUserPresetDialog();
    static juce::File getUserPresetDir();
    void paintTopBar(juce::Graphics& g, juce::Rectangle<int> area);
    void paintRackFaceplate(juce::Graphics& g, juce::Rectangle<int> rack);
    void paintPhonesJack(juce::Graphics& g, juce::Rectangle<float> area);
    void paintCardSlot(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title, const juce::String& sub);

    void openDataCardMenu();
    void openPcmCardMenu();
    void openImportExportMenu();
    void launchLoadSampleDialog(int slot, bool folderMode);
    void launchImportSysexDialog();
    void launchExportSysexDialog();

    void mouseDown(const juce::MouseEvent& e) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(N1080AudioProcessorEditor)
};

} // namespace n1080
