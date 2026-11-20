#pragma once

#include <functional>
#include <memory>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace voxcue {

namespace colours {
const juce::Colour background{0xff121418};
const juce::Colour panel{0xff1b1e24};
const juce::Colour panelEdge{0xff2a2f38};
const juce::Colour control{0xff262a32};
const juce::Colour text{0xffe4e7ee};
const juce::Colour dim{0xff8a909c};
const juce::Colour accent{0xff35d0c0};    // teal
const juce::Colour accent2{0xffff8f40};   // orange (trigger flash / training)
const juce::Colour warn{0xffff5a5f};
} // namespace colours

class VoxLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    VoxLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(juce::FontOptions(13.0f)); }
    juce::Font getTextButtonFont(juce::TextButton&, int h) override {
        return juce::Font(juce::FontOptions(juce::jmin(13.0f, float(h) * 0.6f), juce::Font::bold));
    }
    // Round 5: eight tabs must fit at 900 px. A fixed 14 px tab font with even padding, instead of the default
    // 0.6 x depth font that made "Capture" / "Settings" tight.
    juce::Font getTabButtonFont(juce::TabBarButton&, float height) override;
    int getTabButtonBestWidth(juce::TabBarButton&, int tabDepth) override;
};

// Simple 0..1 bar meter (vertical or horizontal) with optional peak-hold tick.
class BarMeter final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit BarMeter(juce::Colour c, bool vertical = true) : colour(c), isVertical(vertical) {}
    void setValue(float v);
    void setBarColour(juce::Colour c) { if (c != colour) { colour = c; repaint(); } }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { if (onClick) onClick(); }
    std::function<void()> onClick;   // e.g. the header input meter opens calibration
private:
    juce::Colour colour;
    bool isVertical;
    float value = 0.0f, peak = 0.0f;
};

// Shows the current sung note name and a +-50 cent tuning bar.
class NoteDisplay final : public juce::Component {
public:
    void set(int note, float pitch);
    void paint(juce::Graphics&) override;
private:
    int note = -1;
    float pitch = 0.0f;
};

// A bordered panel with a caption.
class Panel : public juce::Component {
public:
    explicit Panel(juce::String t) : title(std::move(t)) {}
    void paint(juce::Graphics&) override;
    juce::Rectangle<int> content() const { return getLocalBounds().reduced(10).withTrimmedTop(18); }
protected:
    juce::String title;
};

// Owns controls + their APVTS attachments.
class ControlFactory {
public:
    ControlFactory(juce::AudioProcessorValueTreeState& s, juce::Component& o) : apvts(s), owner(o) {}
    struct Labeled {
        juce::Label label;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
        void setBounds(juce::Rectangle<int> r, int labelH = 16);
    };
    struct LabeledCombo {
        juce::Label label;
        juce::ComboBox combo;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
        void setBounds(juce::Rectangle<int> r, int labelH = 16);
    };
    Labeled& knob(const juce::String& id, const juce::String& text);
    Labeled& number(const juce::String& id, const juce::String& text);   // inc/dec box
    Labeled& hslider(const juce::String& id, const juce::String& text);
    LabeledCombo& combo(const juce::String& id, const juce::String& text);
    juce::ToggleButton& toggle(const juce::String& id, const juce::String& text);
    juce::TextButton& modeButton(const juce::String& id, const juce::String& text);
private:
    Labeled& makeSlider(const juce::String& id, const juce::String& text, juce::Slider::SliderStyle,
                        juce::Slider::TextEntryBoxPosition);
    juce::AudioProcessorValueTreeState& apvts;
    juce::Component& owner;
    std::vector<std::unique_ptr<Labeled>> sliders;
    std::vector<std::unique_ptr<LabeledCombo>> combos;
    std::vector<std::unique_ptr<juce::Button>> buttons;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAtts;
};

//==============================================================================
// Horizontal keyboard: in-key keys tinted (from a pitch-class mask), root keys marked, the current
// output note lit and the sung (fractional) pitch shown as a marker line. With onToggle set, clicking a
// key toggles its pitch class (custom scale editing, F18). `collected` (sing in notes) is drawn as dots.
class KeyboardStrip final : public juce::Component, public juce::SettableTooltipClient {
public:
    KeyboardStrip();
    void setState(uint16_t mask, int root, bool keyLock, int note, float pitch, uint16_t collected = 0);
    void setRange(int lowest, int highest);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void(int pitchClass)> onToggle;
private:
    juce::Rectangle<float> keyRect(int note) const;
    int whitesBelow(int note) const;
    float pitchToX(float pitch) const;
    int noteAt(juce::Point<float> p) const;
    int lowest = 24, highest = 96;   // FL: C2 .. C8
    uint16_t mask = 0x0FFF, collected = 0;
    int root = 0, note = -1;
    bool keyLock = true;
    float pitch = 0.0f;
};

// Eight small trigger lamps that flash when a pad fires (the Play tab's view of the Train tab).
class PadLamps final : public juce::Component {
public:
    explicit PadLamps(VoxCueProcessor& p) : proc(p) {}
    void refresh();
    void paint(juce::Graphics&) override;
private:
    VoxCueProcessor& proc;
    float flash[vox::kMaxTriggerSlots] = {};
    int lastFireCount = -1;
};

// Shared helpers for the key display (Play and Key tabs).
struct KeyView {
    static uint16_t mask(VoxCueProcessor&);          // what the notes snap to now
    static int root(VoxCueProcessor&);
    static juce::String status(VoxCueProcessor&);    // "Detected: A Natural Minor (82%) - locked"
};

class PlayPanel final : public Panel {
public:
    explicit PlayPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    NoteDisplay noteDisplay;
    KeyboardStrip keyboard;
    PadLamps lamps;
    juce::Label detectedKey, padsCaption, dialsCaption;
    ControlFactory::LabeledCombo *key, *scale;
    ControlFactory::Labeled *octave, *gain, *stickiness;
    ControlFactory::LabeledCombo* voiceRange;
    juce::Label rangeInfo;
    juce::ToggleButton *keyLock, *autoKey, *chordsOn;
    BarMeter envMeter{colours::accent, false}, aMeter{juce::Colour(0xffe86fff), false},
        eMeter{juce::Colour(0xff7aa7ff), false}, oMeter{juce::Colour(0xffffd166), false};
    juce::Label envL, aL, eL, oL;
};

// Key tab (F16-F20): manual key + custom scale, sing in notes, auto key detection.
class KeyPanel final : public Panel {
public:
    explicit KeyPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    juce::Label manualCaption, singCaption, autoCaption, keyboardCaption;
    ControlFactory::LabeledCombo *key, *scale;
    juce::ToggleButton *keyLock, *autoKey;
    juce::Label notesInfo, chordsWarning;
    juce::TextButton singBtn{"Sing in notes"}, applyBtn{"Apply"};
    juce::Label collected, suggestion;
    juce::TextButton redetect{"Re-detect"};
    ControlFactory::Labeled* threshold;
    juce::Label autoStatus;
    KeyboardStrip keyboard;
    juce::String applyMessage;
    int applyMessageTicks = 0, lastApplied = 0;
};

class ChordsPanel final : public Panel {
public:
    explicit ChordsPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    ControlFactory::LabeledCombo *preset, *voicing;
    ControlFactory::Labeled *inversion, *octave, *channel;
    juce::ToggleButton *chordsOn, *rootBass, *follow, *melody;
    ControlFactory::LabeledCombo* degree[7];
    juce::Label chordCaption, keyInfo, warning, hint;
    int lastRoot = -1, lastScale = -1, lastMask = -1, lastDeg[7] = {-1, -1, -1, -1, -1, -1, -1};
};

class TriggerPad final : public juce::Component {
public:
    TriggerPad(VoxCueProcessor&, int slot);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh(bool fired, float confidence);
private:
    VoxCueProcessor& proc;
    const int slot;
    ControlFactory f;
    juce::Label name, badge;
    ControlFactory::Labeled *note, *vel;
    juce::ToggleButton *enabled, *dynVel;
    juce::TextButton train{"Train"}, clear{"Clear"};
    BarMeter consistency{colours::accent, false};
    juce::Label info;
    float flash = 0.0f;
    float lastConf = 0.0f;
    bool training = false;
};

class TriggersPanel final : public Panel {
public:
    explicit TriggersPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    ControlFactory::Labeled *minInterval, *noteLength, *minMatch, *fixedVel, *window, *perPass;
    juce::ToggleButton *dynVel, *ignoreSung;
    juce::Label hint, progress, sungCount;
    std::vector<std::unique_ptr<TriggerPad>> pads;
    int lastFireCount = 0;
};

// One control dial (ENV / AAA / EEE / OOO): meter, on, CC, output range and MAP (F42-F44).
class DialColumn final : public juce::Component {
public:
    DialColumn(VoxCueProcessor&, int dial, const juce::String& name, juce::Colour);
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh(float value);
private:
    VoxCueProcessor& proc;
    const int dial;
    ControlFactory f;
    BarMeter meter;
    juce::Label caption;
    juce::ToggleButton* on;
    ControlFactory::Labeled *cc, *outMin, *outMax;
    juce::TextButton map{"MAP"};
    int highlightTicks = 0;
};

class ExpressionPanel final : public Panel {
public:
    explicit ExpressionPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    std::unique_ptr<DialColumn> dials[vox::kNumDials];
    juce::Label status;
    ControlFactory::Labeled *attack, *release, *floorDb, *ceilDb, *smoothing;
};

// MIDI routing (channels, pitch bend) + the expression CC section.
class AssignPanel final : public Panel {
public:
    explicit AssignPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    juce::Label midiCaption, bendCaption, hint;
    ControlFactory::Labeled *noteCh, *trigCh, *exprCh, *bendRange;
    ControlFactory::LabeledCombo *bendMode, *bendTarget;
    ExpressionPanel expression;
};

class SettingsPanel final : public Panel {
public:
    explicit SettingsPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    juce::Label audioCaption, pitchCaption, trigCaption, latency, stickyInfo;
    ControlFactory::Labeled *noteGate, *minConf, *minNote, *hyst, *onset, *noteVel, *scoop;
    ControlFactory::Labeled *trigSens, *trigGate, *previewLevel, *gain;
    juce::ToggleButton *noteDynVel, *reportLatency, *advanced, *latComp, *glide;
    ControlFactory::LabeledCombo* monitor;
};

// Header profile selector (F03): combo + Save + menu (Save as, Duplicate, Rename, Delete...).
class ProfileBar final : public juce::Component {
public:
    explicit ProfileBar(VoxCueProcessor&);
    void resized() override;
    void refreshList();
    void refresh();   // cheap; called from the editor timer
private:
    void choose();
    void save();
    void saveAs(const juce::String& name);
    void menuResult(int result);
    void showMenu();
    void promptName(const juce::String& title, const juce::String& initial,
                    std::function<void(const juce::String&)> onOk);
    void showError(const juce::String& message);
    VoxCueProcessor& proc;
    juce::ComboBox combo;
    juce::TextButton saveBtn{"Save"}, menuBtn{"..."};
    juce::String shownName;
    int savedFlash = 0;
    juce::Component::SafePointer<ProfileBar> safeThis{this};
};

// Mic calibration wizard (F45): quiet step, voice step, result with Apply / Retry / Cancel.
class CalibrationOverlay final : public juce::Component {
public:
    explicit CalibrationOverlay(VoxCueProcessor&);
    void open();
    void close();
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override {}   // swallow clicks behind the card
    void refresh();
private:
    enum class Page { Intro, Running, Result };
    void show(Page);
    juce::Rectangle<int> card() const;
    VoxCueProcessor& proc;
    Page page = Page::Intro;
    juce::Label heading, body, values;
    BarMeter progress{colours::accent, false}, level{colours::accent2, false};
    juce::TextButton startBtn{"Start"}, applyBtn{"Apply"}, retryBtn{"Retry"}, cancelBtn{"Cancel"};
    vox::CalibrationResult result;
    bool sawRunning = false;
};

class CapturePanel;

// Learn tab (F50): short step-by-step text guides (LearnContent.cpp). No videos or external assets.
class LearnPanel final : public Panel {
public:
    LearnPanel();
    void resized() override;
    void select(int index);
    int selected() const { return current; }
private:
    std::vector<std::unique_ptr<juce::TextButton>> items;
    juce::Label heading;
    juce::TextEditor text;
    int current = -1;
};

//==============================================================================
class VoxCueEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VoxCueEditor(VoxCueProcessor&);
    ~VoxCueEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    // Used by the screenshot harness.
    juce::TabbedComponent& getTabs() { return tabs; }
    void openCalibration() { calibration.open(); }
    LearnPanel& getLearn() { return *learnPanel; }
private:
    void timerCallback() override;

    VoxCueProcessor& proc;
    VoxLookAndFeel lnf;
    ControlFactory f;
    juce::Label title;
    juce::TextButton *pitchBtn, *trigBtn, *exprBtn;
    ProfileBar profileBar;
    BarMeter inputMeter{colours::accent, false};
    juce::Label levelLabel;
    juce::TextButton calibrate{"Calibrate"}, panic{"Panic"};

    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    PlayPanel* playPanel;
    KeyPanel* keyPanel;
    TriggersPanel* triggersPanel;
    ChordsPanel* chordsPanel;
    AssignPanel* assignPanel;
    CapturePanel* capturePanel;
    SettingsPanel* settingsPanel;
    LearnPanel* learnPanel;
    CalibrationOverlay calibration;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoxCueEditor)
};

} // namespace voxcue
