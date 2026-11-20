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
};

// Simple 0..1 bar meter (vertical or horizontal) with optional peak-hold tick.
class BarMeter final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit BarMeter(juce::Colour c, bool vertical = true) : colour(c), isVertical(vertical) {}
    void setValue(float v);
    void paint(juce::Graphics&) override;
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
// Horizontal keyboard: in-scale keys tinted, root keys marked, the current output note lit and the
// sung (fractional) pitch shown as a marker line.
class KeyboardStrip final : public juce::Component {
public:
    KeyboardStrip();
    void setState(int root, int scaleIndex, bool keyLock, int note, float pitch);
    void paint(juce::Graphics&) override;
    static constexpr int kLowest = 24, kHighest = 96;   // FL: C2 .. C8
private:
    juce::Rectangle<float> keyRect(int note) const;
    float pitchToX(float pitch) const;
    int root = 0, scaleIndex = 0, note = -1;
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
    ControlFactory::Labeled *octave, *gain;
    juce::ToggleButton *keyLock, *autoKey, *chordsOn;
    BarMeter envMeter{colours::accent, false}, aMeter{juce::Colour(0xffe86fff), false},
        eMeter{juce::Colour(0xff7aa7ff), false}, oMeter{juce::Colour(0xffffd166), false};
    juce::Label envL, aL, eL, oL;
};

class ChordsPanel final : public Panel {
public:
    explicit ChordsPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    ControlFactory::LabeledCombo *voicing;
    ControlFactory::Labeled* inversion;
    juce::ToggleButton *chordsOn, *rootBass;
    ControlFactory::LabeledCombo* degree[7];
    juce::Label chordCaption, keyInfo, hint;
    int lastRoot = -1, lastScale = -1;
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
    juce::Label name;
    ControlFactory::Labeled* note;
    juce::ToggleButton* enabled;
    juce::TextButton train{"Train"}, clear{"Clear"};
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
    ControlFactory::Labeled *minInterval, *noteLength, *minMatch, *fixedVel;
    juce::ToggleButton* dynVel;
    juce::Label hint;
    std::vector<std::unique_ptr<TriggerPad>> pads;
    int lastFireCount = 0;
};

class ExpressionPanel final : public Panel {
public:
    explicit ExpressionPanel(VoxCueProcessor&);
    void resized() override;
    void refresh();
private:
    VoxCueProcessor& proc;
    ControlFactory f;
    BarMeter envMeter{colours::accent}, aMeter{juce::Colour(0xffe86fff)}, eMeter{juce::Colour(0xff7aa7ff)},
        oMeter{juce::Colour(0xffffd166)};
    juce::Label envL, aL, eL, oL, formants;
    juce::ToggleButton *envOn, *vowelOn;
    ControlFactory::Labeled *envCC, *ccA, *ccE, *ccO;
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
    ControlFactory::LabeledCombo* bendMode;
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
    juce::Label audioCaption, pitchCaption, trigCaption, latency;
    ControlFactory::Labeled *noteGate, *minConf, *minNote, *hyst, *noteVel;
    ControlFactory::Labeled *trigSens, *trigGate, *previewLevel, *gain;
    juce::ToggleButton *noteDynVel, *reportLatency;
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

class CapturePanel;

//==============================================================================
class VoxCueEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VoxCueEditor(VoxCueProcessor&);
    ~VoxCueEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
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
    juce::TextButton panic{"Panic"};

    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    PlayPanel* playPanel;
    TriggersPanel* triggersPanel;
    ChordsPanel* chordsPanel;
    AssignPanel* assignPanel;
    CapturePanel* capturePanel;
    SettingsPanel* settingsPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoxCueEditor)
};

} // namespace voxcue
