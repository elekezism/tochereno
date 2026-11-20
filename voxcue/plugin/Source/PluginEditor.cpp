#include "PluginEditor.h"
#include "CaptureView.h"

#include <cmath>

namespace voxcue {

using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

//==============================================================================
// LookAndFeel
VoxLookAndFeel::VoxLookAndFeel() {
    using namespace colours;
    setColourScheme({background, panel, control, panelEdge, text, accent, juce::Colours::black, accent, text});
    setColour(juce::ResizableWindow::backgroundColourId, background);
    setColour(juce::Label::textColourId, text);
    setColour(juce::Slider::thumbColourId, accent);
    setColour(juce::Slider::trackColourId, accent.withAlpha(0.7f));
    setColour(juce::Slider::backgroundColourId, control);
    setColour(juce::Slider::rotarySliderFillColourId, accent);
    setColour(juce::Slider::rotarySliderOutlineColourId, control);
    setColour(juce::Slider::textBoxTextColourId, text);
    setColour(juce::Slider::textBoxBackgroundColourId, control);
    setColour(juce::Slider::textBoxOutlineColourId, panelEdge);
    setColour(juce::ComboBox::backgroundColourId, control);
    setColour(juce::ComboBox::outlineColourId, panelEdge);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, accent);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha(0.35f));
    setColour(juce::TextButton::buttonColourId, control);
    setColour(juce::TextButton::buttonOnColourId, accent.darker(0.3f));
    setColour(juce::TextButton::textColourOffId, dim);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::ToggleButton::textColourId, text);
    setColour(juce::ToggleButton::tickColourId, accent);
    setColour(juce::ToggleButton::tickDisabledColourId, dim);
    setColour(juce::TabbedButtonBar::tabOutlineColourId, panelEdge);
    setColour(juce::TabbedButtonBar::frontOutlineColourId, accent);
    setColour(juce::TabbedComponent::outlineColourId, panelEdge);
    setColour(juce::TabbedComponent::backgroundColourId, background);
    setColour(juce::TextEditor::backgroundColourId, control);
    setColour(juce::TextEditor::textColourId, text);
    setColour(juce::TextEditor::highlightColourId, accent.withAlpha(0.4f));
    setColour(juce::TextEditor::outlineColourId, panelEdge);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::Label::textWhenEditingColourId, text);
    setColour(juce::Label::backgroundWhenEditingColourId, control);
    setColour(juce::Label::outlineWhenEditingColourId, accent);
}

void VoxLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                      juce::Slider& s) {
    const auto bounds = juce::Rectangle<int>(x, y, w, h).toFloat().reduced(3.0f);
    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const float lineW = juce::jmax(2.5f, radius * 0.16f);
    const float arcR = radius - lineW * 0.5f;

    juce::Path track;
    track.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, start, end, true);
    g.setColour(colours::control.brighter(0.15f));
    g.strokePath(track, juce::PathStrokeType(lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc(c.x, c.y, arcR, arcR, 0.0f, start, angle, true);
    g.setColour(s.isEnabled() ? colours::accent : colours::dim);
    g.strokePath(value, juce::PathStrokeType(lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto tip = c.getPointOnCircumference(arcR * 0.55f, angle);
    g.setColour(colours::text);
    g.drawLine({c, tip}, 2.0f);
}

void VoxLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over,
                                          bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    auto c = bg;
    if (down) c = c.brighter(0.2f);
    else if (over) c = c.brighter(0.08f);
    g.setColour(c);
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(b.getToggleState() ? colours::accent : colours::panelEdge);
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
}

void VoxLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    auto r = juce::Rectangle<int>(0, 0, w, h).toFloat().reduced(0.5f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(box.hasKeyboardFocus(true) ? colours::accent : colours::panelEdge);
    g.drawRoundedRectangle(r, 4.0f, 1.0f);
    juce::Path arrow;
    const float ax = float(w) - 14.0f, ay = float(h) * 0.5f;
    arrow.addTriangle(ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled() ? 1.0f : 0.3f));
    g.fillPath(arrow);
}

//==============================================================================
// Widgets
void BarMeter::setValue(float v) {
    v = juce::jlimit(0.0f, 1.0f, v);
    value = v > value ? v : value * 0.8f + v * 0.2f;   // fast attack, smooth release
    peak = v > peak ? v : juce::jmax(0.0f, peak - 0.01f);
    repaint();
}

void BarMeter::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(colours::control);
    g.fillRoundedRectangle(r, 3.0f);
    auto fill = r.reduced(2.0f);
    juce::Rectangle<float> bar, tick;
    if (isVertical) {
        bar = fill.withTop(fill.getBottom() - fill.getHeight() * value);
        tick = fill.withTop(fill.getBottom() - fill.getHeight() * peak).withHeight(2.0f);
    } else {
        bar = fill.withWidth(fill.getWidth() * value);
        tick = fill.withX(fill.getX() + fill.getWidth() * peak - 2.0f).withWidth(2.0f);
    }
    g.setGradientFill(isVertical
                          ? juce::ColourGradient(colour, fill.getBottomLeft(), colour.brighter(0.4f), fill.getTopLeft(), false)
                          : juce::ColourGradient(colour.darker(0.3f), fill.getTopLeft(), colour, fill.getTopRight(), false));
    g.fillRoundedRectangle(bar, 2.0f);
    if (peak > 0.01f) {
        g.setColour(colours::text.withAlpha(0.7f));
        g.fillRect(tick);
    }
}

void NoteDisplay::set(int n, float p) {
    if (n == note && std::abs(p - pitch) < 0.005f) return;
    note = n;
    pitch = p;
    repaint();
}

void NoteDisplay::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(colours::background);
    g.fillRoundedRectangle(r, 6.0f);
    auto inner = r.reduced(10.0f);
    auto meter = inner.removeFromBottom(16.0f);

    const bool voiced = note >= 0 && pitch > 0.0f;
    g.setColour(voiced ? colours::text : colours::dim);
    g.setFont(juce::Font(juce::FontOptions(juce::jmin(96.0f, inner.getHeight() * 0.8f), juce::Font::bold)));
    g.drawText(voiced ? midiNoteName(note) : juce::String("--"), inner, juce::Justification::centred);

    // cents bar relative to the nearest semitone of the sung pitch
    g.setColour(colours::control);
    g.fillRoundedRectangle(meter, 3.0f);
    g.setColour(colours::dim);
    g.fillRect(meter.getCentreX() - 0.5f, meter.getY(), 1.0f, meter.getHeight());
    if (voiced) {
        const float cents = (pitch - std::round(pitch)) * 100.0f;
        const float x = meter.getCentreX() + (cents / 50.0f) * meter.getWidth() * 0.5f;
        const bool inTune = std::abs(cents) < 10.0f;
        g.setColour(inTune ? colours::accent : colours::accent2);
        g.fillRoundedRectangle(juce::Rectangle<float>(6.0f, meter.getHeight()).withCentre({x, meter.getCentreY()}),
                               2.0f);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText(juce::String(juce::roundToInt(cents)) + " ct", inner.removeFromTop(14.0f),
                   juce::Justification::centredRight);
    }
}

void Panel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(colours::panel);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(colours::panelEdge);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);
    g.setColour(colours::dim);
    g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
    g.drawText(title.toUpperCase(), getLocalBounds().reduced(12, 6).removeFromTop(14), juce::Justification::left);
}

//==============================================================================
// ControlFactory
static void styleLabel(juce::Label& l, const juce::String& text, juce::Justification j = juce::Justification::centred) {
    l.setText(text, juce::dontSendNotification);
    l.setJustificationType(j);
    l.setColour(juce::Label::textColourId, colours::dim);
    l.setFont(juce::Font(juce::FontOptions(12.0f)));
    l.setMinimumHorizontalScale(0.7f);
}

void ControlFactory::Labeled::setBounds(juce::Rectangle<int> r, int labelH) {
    label.setBounds(r.removeFromTop(labelH));
    slider.setBounds(r);
}

void ControlFactory::LabeledCombo::setBounds(juce::Rectangle<int> r, int labelH) {
    label.setBounds(r.removeFromTop(labelH));
    combo.setBounds(r.withSizeKeepingCentre(r.getWidth(), juce::jmin(r.getHeight(), 26)));
}

ControlFactory::Labeled& ControlFactory::makeSlider(const juce::String& id, const juce::String& text,
                                                    juce::Slider::SliderStyle style,
                                                    juce::Slider::TextEntryBoxPosition box) {
    auto c = std::make_unique<Labeled>();
    styleLabel(c->label, text);
    c->slider.setSliderStyle(style);
    c->slider.setTextBoxStyle(box, false, 64, 18);
    if (auto* p = apvts.getParameter(id)) c->slider.setTooltip(p->getName(64));
    c->att = std::make_unique<SA>(apvts, id, c->slider);
    owner.addAndMakeVisible(c->label);
    owner.addAndMakeVisible(c->slider);
    sliders.push_back(std::move(c));
    return *sliders.back();
}

ControlFactory::Labeled& ControlFactory::knob(const juce::String& id, const juce::String& text) {
    return makeSlider(id, text, juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
}

ControlFactory::Labeled& ControlFactory::number(const juce::String& id, const juce::String& text) {
    auto& l = makeSlider(id, text, juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft);
    l.slider.setIncDecButtonsMode(juce::Slider::incDecButtonsDraggable_Vertical);
    return l;
}

ControlFactory::Labeled& ControlFactory::hslider(const juce::String& id, const juce::String& text) {
    return makeSlider(id, text, juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
}

ControlFactory::LabeledCombo& ControlFactory::combo(const juce::String& id, const juce::String& text) {
    auto c = std::make_unique<LabeledCombo>();
    styleLabel(c->label, text, juce::Justification::left);
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter(id)))
        c->combo.addItemList(p->choices, 1);
    c->att = std::make_unique<CA>(apvts, id, c->combo);
    owner.addAndMakeVisible(c->label);
    owner.addAndMakeVisible(c->combo);
    combos.push_back(std::move(c));
    return *combos.back();
}

juce::ToggleButton& ControlFactory::toggle(const juce::String& id, const juce::String& text) {
    auto b = std::make_unique<juce::ToggleButton>(text);
    buttonAtts.push_back(std::make_unique<BA>(apvts, id, *b));
    owner.addAndMakeVisible(*b);
    buttons.push_back(std::move(b));
    return static_cast<juce::ToggleButton&>(*buttons.back());
}

juce::TextButton& ControlFactory::modeButton(const juce::String& id, const juce::String& text) {
    auto b = std::make_unique<juce::TextButton>(text);
    b->setClickingTogglesState(true);
    buttonAtts.push_back(std::make_unique<BA>(apvts, id, *b));
    owner.addAndMakeVisible(*b);
    buttons.push_back(std::move(b));
    return static_cast<juce::TextButton&>(*buttons.back());
}

static void showNoteNames(juce::Slider& s) {
    s.textFromValueFunction = [](double v) { return midiNoteName(juce::roundToInt(v)); };
    s.updateText();
}

//==============================================================================
// Keyboard strip
namespace {
bool isBlackKey(int note) {
    const int pc = ((note % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}
int whitesBelow(int note) {
    int n = 0;
    for (int k = KeyboardStrip::kLowest; k < note; ++k) n += isBlackKey(k) ? 0 : 1;
    return n;
}
} // namespace

KeyboardStrip::KeyboardStrip() { setInterceptsMouseClicks(false, false); }

void KeyboardStrip::setState(int r, int sc, bool lock, int n, float p) {
    if (r == root && sc == scaleIndex && lock == keyLock && n == note && std::abs(p - pitch) < 0.01f) return;
    root = r;
    scaleIndex = sc;
    keyLock = lock;
    note = n;
    pitch = p;
    repaint();
}

juce::Rectangle<float> KeyboardStrip::keyRect(int n) const {
    const float ww = float(getWidth()) / float(whitesBelow(kHighest + 1));
    const float h = float(getHeight());
    if (!isBlackKey(n)) return {float(whitesBelow(n)) * ww, 0.0f, ww, h};
    const float bw = ww * 0.62f;
    return {float(whitesBelow(n)) * ww - bw * 0.5f, 0.0f, bw, h * 0.6f};
}

float KeyboardStrip::pitchToX(float p) const {
    const int lo = int(std::floor(p));
    const float frac = p - float(lo);
    return keyRect(lo).getCentreX() * (1.0f - frac) + keyRect(lo + 1).getCentreX() * frac;
}

void KeyboardStrip::paint(juce::Graphics& g) {
    const auto sc = vox::Scale(juce::jlimit(0, int(vox::Scale::Count) - 1, scaleIndex));
    const juce::Colour whiteBase{0xffd9dde4}, whiteOut{0xff9ea4ae}, blackBase{0xff1c1f25};
    for (int pass = 0; pass < 2; ++pass) {   // whites first, then blacks on top
        for (int n = kLowest; n <= kHighest; ++n) {
            if (isBlackKey(n) != (pass == 1)) continue;
            const auto r = keyRect(n).reduced(pass == 0 ? 0.5f : 0.0f, 0.0f);
            const bool in = vox::inScale(n, root, sc);
            juce::Colour c;
            if (pass == 0) c = in ? whiteBase.interpolatedWith(colours::accent, 0.28f) : (keyLock ? whiteOut : whiteBase);
            else c = in ? blackBase.interpolatedWith(colours::accent, 0.45f) : blackBase;
            if (n == note) c = pass == 0 ? colours::accent : colours::accent.brighter(0.2f);
            g.setColour(c);
            g.fillRoundedRectangle(r.withTrimmedTop(-3.0f), 3.0f);
            g.setColour(colours::background.withAlpha(0.6f));
            g.drawRoundedRectangle(r.withTrimmedTop(-3.0f), 3.0f, 1.0f);
            if (((n % 12) + 12) % 12 == root) {   // key root marker
                g.setColour(colours::accent2);
                const float d = juce::jmin(6.0f, r.getWidth() * 0.35f);
                g.fillEllipse(r.getCentreX() - d * 0.5f, r.getBottom() - d - (pass == 0 ? 16.0f : 4.0f), d, d);
            }
            if (pass == 0 && n % 12 == 0 && r.getWidth() > 12.0f) {
                g.setColour(n == note ? colours::background : juce::Colour(0xff4a505a));
                g.setFont(juce::Font(juce::FontOptions(juce::jmin(11.0f, r.getWidth() * 0.5f))));
                g.drawText(midiNoteName(n), r.withTrimmedBottom(1.0f).removeFromBottom(13.0f),
                           juce::Justification::centred);
            }
        }
    }
    if (pitch > float(kLowest) && pitch < float(kHighest)) {   // sung pitch marker
        const float x = pitchToX(pitch);
        g.setColour(colours::warn);
        g.fillRect(x - 1.0f, 0.0f, 2.0f, float(getHeight()));
    }
}

//==============================================================================
// Pad lamps
void PadLamps::refresh() {
    const int fc = proc.ui.fireCount.load();
    const int slot = proc.ui.fireSlot.load();
    bool dirty = false;
    for (int i = 0; i < vox::kMaxTriggerSlots; ++i) {
        if (flash[i] > 0.01f) dirty = true;
        flash[i] *= 0.82f;
    }
    if (lastFireCount >= 0 && fc != lastFireCount && slot >= 0 && slot < vox::kMaxTriggerSlots) {
        flash[slot] = 1.0f;
        dirty = true;
    }
    if (lastFireCount < 0) dirty = true;
    lastFireCount = fc;
    if (dirty) repaint();
}

void PadLamps::paint(juce::Graphics& g) {
    const int n = vox::kMaxTriggerSlots;
    const float w = float(getWidth()) / float(n);
    const bool trigOn = proc.apvts.getRawParameterValue(pid::triggersOn)->load() > 0.5f;
    for (int i = 0; i < n; ++i) {
        auto r = juce::Rectangle<float>(float(i) * w, 0.0f, w, float(getHeight())).reduced(3.0f);
        const bool trained = proc.ui.examples[size_t(i)].load() > 0;
        const bool on = proc.apvts.getRawParameterValue(pid::slotOn(i))->load() > 0.5f;
        g.setColour(colours::control.interpolatedWith(colours::accent2, flash[i] * 0.8f));
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(trained && on && trigOn ? colours::accent2.withAlpha(0.7f) : colours::panelEdge);
        g.drawRoundedRectangle(r, 6.0f, 1.0f);
        g.setColour(trained && on ? colours::text : colours::dim);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawFittedText(proc.getSlotName(i), r.reduced(4.0f).toNearestInt(), juce::Justification::centred, 2, 0.7f);
    }
}

//==============================================================================
// Play panel
PlayPanel::PlayPanel(VoxCueProcessor& p) : Panel("Play"), proc(p), f(p.apvts, *this), lamps(p) {
    addAndMakeVisible(noteDisplay);
    addAndMakeVisible(keyboard);
    addAndMakeVisible(lamps);
    styleLabel(detectedKey, "", juce::Justification::centredLeft);
    styleLabel(padsCaption, "TRIGGER PADS", juce::Justification::centredLeft);
    styleLabel(dialsCaption, "CONTROL DIALS", juce::Justification::centredLeft);
    for (auto* l : {&detectedKey, &padsCaption, &dialsCaption}) addAndMakeVisible(*l);
    styleLabel(envL, "ENV", juce::Justification::centredLeft);
    styleLabel(aL, "AAA", juce::Justification::centredLeft);
    styleLabel(eL, "EEE", juce::Justification::centredLeft);
    styleLabel(oL, "OOO", juce::Justification::centredLeft);
    for (auto* l : {&envL, &aL, &eL, &oL}) addAndMakeVisible(*l);
    for (auto* m : {&envMeter, &aMeter, &eMeter, &oMeter}) addAndMakeVisible(*m);

    key = &f.combo(pid::root, "Key");
    scale = &f.combo(pid::scale, "Scale");
    keyLock = &f.toggle(pid::keyLock, "Key lock (snap to scale)");
    autoKey = &f.toggle(pid::autoKey, "Auto-detect key");
    chordsOn = &f.toggle(pid::chordsOn, "Chords");
    chordsOn->setTooltip("Play a chord on every sung note (configure on the Chords tab)");
    octave = &f.number(pid::octave, "Octave shift");
    gain = &f.knob(pid::inputGain, "Input level");
}

void PlayPanel::resized() {
    auto r = content();
    // Scales with the window: the top row, keyboard and pad strip all grow when the editor is enlarged.
    auto top = r.removeFromTop(juce::jlimit(120, 260, r.getHeight() * 2 / 5));
    auto left = top.removeFromLeft(juce::jlimit(200, 400, top.getWidth() * 3 / 10));
    detectedKey.setBounds(left.removeFromBottom(20));
    noteDisplay.setBounds(left.reduced(0, 2));

    top.removeFromLeft(14);
    const int colW = top.getWidth() / 3;
    auto c1 = top.removeFromLeft(colW).reduced(4, 0);
    auto c2 = top.removeFromLeft(colW).reduced(4, 0);
    auto c3 = top.reduced(4, 0);
    key->setBounds(c1.removeFromTop(46));
    scale->setBounds(c1.removeFromTop(46));
    keyLock->setBounds(c2.removeFromTop(24));
    autoKey->setBounds(c2.removeFromTop(24));
    chordsOn->setBounds(c2.removeFromTop(24));
    octave->setBounds(c2.removeFromTop(46).withTrimmedRight(juce::jmax(0, c2.getWidth() - 150)));
    const int knob = juce::jmin(juce::jmax(110, c3.getHeight() * 3 / 4), c3.getHeight(), c3.getWidth());
    gain->setBounds(c3.removeFromTop(knob).withSizeKeepingCentre(knob, knob));

    r.removeFromTop(8);
    keyboard.setBounds(r.removeFromTop(juce::jlimit(56, 200, r.getHeight() / 2)));
    r.removeFromTop(8);

    auto dials = r.removeFromRight(juce::jmin(300, r.getWidth() * 2 / 5));
    padsCaption.setBounds(r.removeFromTop(16));
    lamps.setBounds(r.withTrimmedRight(10).withHeight(juce::jmin(r.getHeight(), 140)));

    dialsCaption.setBounds(dials.removeFromTop(16));
    const int rowH = juce::jmax(10, juce::jmin(32, dials.getHeight() / 4));
    BarMeter* meters[4] = {&envMeter, &aMeter, &eMeter, &oMeter};
    juce::Label* labels[4] = {&envL, &aL, &eL, &oL};
    for (int i = 0; i < 4; ++i) {
        auto row = dials.removeFromTop(rowH);
        labels[i]->setBounds(row.removeFromLeft(40));
        meters[i]->setBounds(row.reduced(0, 3));
    }
}

void PlayPanel::refresh() {
    const int note = proc.ui.note.load();
    const float pitch = proc.ui.pitch.load();
    noteDisplay.set(note, pitch);
    lamps.refresh();
    envMeter.setValue(proc.ui.env.load());
    aMeter.setValue(proc.ui.vowelA.load());
    eMeter.setValue(proc.ui.vowelE.load());
    oMeter.setValue(proc.ui.vowelO.load());

    const bool autoK = proc.apvts.getRawParameterValue(pid::autoKey)->load() > 0.5f;
    key->combo.setEnabled(!autoK);
    scale->combo.setEnabled(!autoK);
    const float conf = proc.ui.keyConfidence.load();
    int root = juce::roundToInt(proc.apvts.getRawParameterValue(pid::root)->load());
    int sc = juce::roundToInt(proc.apvts.getRawParameterValue(pid::scale)->load());
    if (autoK && conf > 0.0f) {   // show what the engine actually uses
        root = proc.ui.keyRoot.load();
        sc = int(proc.ui.keyMinor.load() ? vox::Scale::NaturalMinor : vox::Scale::Major);
    }
    keyboard.setState(root, sc, proc.apvts.getRawParameterValue(pid::keyLock)->load() > 0.5f, note,
                      proc.ui.voiced.load() || note >= 0 ? pitch : 0.0f);

    juce::String txt;
    if (conf > 0.0f)
        txt = "Detected: " + keyNames()[juce::jlimit(0, 11, proc.ui.keyRoot.load())]
              + (proc.ui.keyMinor.load() ? " minor" : " major") + "  (" + juce::String(juce::roundToInt(conf * 100))
              + "%)";
    else
        txt = autoK ? "Detecting key... sing a phrase" : "";
    detectedKey.setText(txt, juce::dontSendNotification);
    detectedKey.setColour(juce::Label::textColourId, autoK && conf > 0.6f ? colours::accent : colours::dim);
}

//==============================================================================
// Chords panel
ChordsPanel::ChordsPanel(VoxCueProcessor& p) : Panel("Chords"), proc(p), f(p.apvts, *this) {
    chordsOn = &f.toggle(pid::chordsOn, "Chords on");
    voicing = &f.combo(pid::voicing, "Voicing");
    inversion = &f.number(pid::inversion, "Inversion");
    rootBass = &f.toggle(pid::rootBass, "Add root bass");
    static const char* const roman[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    for (int d = 0; d < 7; ++d) degree[d] = &f.combo(pid::degree(d), roman[d]);
    styleLabel(chordCaption, "CHORD PER SCALE DEGREE  (Auto = diatonic triad of the key)", juce::Justification::centredLeft);
    styleLabel(keyInfo, "", juce::Justification::centredRight);
    styleLabel(hint,
               "Every sung note plays the chord assigned to its scale degree in the key chosen on the Play tab. "
               "Chords need a 7-note scale (Major, minor modes...). They are sent on the note channel "
               "(see Assign) and can be recorded on the Capture tab.",
               juce::Justification::topLeft);
    hint.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&chordCaption, &keyInfo, &hint}) addAndMakeVisible(*l);
}

void ChordsPanel::resized() {
    auto r = content();
    auto row = r.removeFromTop(48);
    chordsOn->setBounds(row.removeFromLeft(110).withSizeKeepingCentre(110, 24).translated(0, 8));
    voicing->setBounds(row.removeFromLeft(150).reduced(4, 0));
    inversion->setBounds(row.removeFromLeft(130).reduced(4, 0));
    rootBass->setBounds(row.removeFromLeft(150).withSizeKeepingCentre(150, 24).translated(8, 8));
    keyInfo.setBounds(row.withTrimmedTop(16));

    r.removeFromTop(14);
    chordCaption.setBounds(r.removeFromTop(18));
    auto degRow = r.removeFromTop(50);
    const int dw = degRow.getWidth() / 7;
    for (int d = 0; d < 7; ++d) degree[d]->setBounds(degRow.removeFromLeft(dw).reduced(3, 0), 18);
    r.removeFromTop(14);
    hint.setBounds(r.removeFromTop(60));
}

void ChordsPanel::refresh() {
    const bool chords = proc.apvts.getRawParameterValue(pid::chordsOn)->load() > 0.5f;
    for (auto* d : degree) d->combo.setEnabled(chords);
    voicing->combo.setEnabled(chords);
    inversion->slider.setEnabled(chords);
    rootBass->setEnabled(chords);

    const int root = juce::roundToInt(proc.apvts.getRawParameterValue(pid::root)->load());
    const int sc = juce::roundToInt(proc.apvts.getRawParameterValue(pid::scale)->load());
    if (root == lastRoot && sc == lastScale) return;
    lastRoot = root;
    lastScale = sc;
    const auto scale = vox::Scale(juce::jlimit(0, int(vox::Scale::Count) - 1, sc));
    const auto& steps = vox::scaleSteps(scale);
    static const char* const roman[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    for (int d = 0; d < 7; ++d) {
        juce::String t = roman[d];
        if (steps.size() == 7) t << "  (" << keyNames()[(root + steps[size_t(d)]) % 12] << ")";
        degree[d]->label.setText(t, juce::dontSendNotification);
    }
    keyInfo.setText("Key: " + keyNames()[juce::jlimit(0, 11, root)] + " " + vox::scaleName(scale)
                        + (steps.size() == 7 ? juce::String() : juce::String("  (chords need a 7-note scale)")),
                    juce::dontSendNotification);
}

//==============================================================================
// Trigger pad
TriggerPad::TriggerPad(VoxCueProcessor& p, int s) : proc(p), slot(s), f(p.apvts, *this) {
    name.setText(proc.getSlotName(slot), juce::dontSendNotification);
    name.setEditable(false, true, false);
    name.setJustificationType(juce::Justification::centredLeft);
    name.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    name.setTooltip("Double-click to rename");
    name.onTextChange = [this] { proc.setSlotName(slot, name.getText()); };
    addAndMakeVisible(name);

    note = &f.number(pid::slotNote(slot), "");
    showNoteNames(note->slider);
    note->label.setVisible(false);
    enabled = &f.toggle(pid::slotOn(slot), "");
    enabled->setTooltip("Enable this slot");

    train.setTooltip("Arm training: make the sound 5-10 times, then click again to stop");
    train.onClick = [this] { proc.requestArmTraining(training ? -1 : slot); };
    clear.setTooltip("Forget all training examples for this slot");
    clear.onClick = [this] {
        if (training) proc.requestArmTraining(-1);
        proc.requestClearSlot(slot);
    };
    addAndMakeVisible(train);
    addAndMakeVisible(clear);
    styleLabel(info, "", juce::Justification::centredRight);
    addAndMakeVisible(info);
}

void TriggerPad::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(3.0f);
    g.setColour(colours::control.interpolatedWith(colours::accent2, flash * 0.6f));
    g.fillRoundedRectangle(r, 7.0f);
    g.setColour(training ? colours::accent2 : colours::panelEdge);
    g.drawRoundedRectangle(r, 7.0f, training ? 2.0f : 1.0f);
}

void TriggerPad::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    auto top = r.removeFromTop(22);
    enabled->setBounds(top.removeFromLeft(26));
    name.setBounds(top);
    r.removeFromTop(4);
    note->slider.setBounds(r.removeFromTop(24));
    r.removeFromTop(6);
    auto btns = r.removeFromTop(26);
    train.setBounds(btns.removeFromLeft(btns.getWidth() * 3 / 5).reduced(0, 0).withTrimmedRight(4));
    clear.setBounds(btns);
    info.setBounds(r.removeFromTop(18));
}

void TriggerPad::refresh(bool fired, float confidence) {
    if (fired) {
        flash = 1.0f;
        lastConf = confidence;
    } else {
        flash *= 0.82f;
    }
    const bool nowTraining = proc.ui.trainingSlot.load() == slot;
    const int ex = proc.ui.examples[size_t(slot)].load();
    train.setButtonText(nowTraining ? "Stop (" + juce::String(ex) + ")" : "Train (" + juce::String(ex) + ")");
    train.setToggleState(nowTraining, juce::dontSendNotification);
    train.setColour(juce::TextButton::buttonColourId, nowTraining ? colours::accent2.darker(0.4f) : colours::control);
    training = nowTraining;

    if (!name.isBeingEdited()) {
        const auto n = proc.getSlotName(slot);
        if (n != name.getText()) name.setText(n, juce::dontSendNotification);
    }
    info.setText(ex == 0 ? juce::String("untrained")
                         : (lastConf > 0.0f ? "match " + juce::String(juce::roundToInt(lastConf * 100)) + "%" : ""),
                 juce::dontSendNotification);
    if (flash > 0.01f || fired) repaint();
}

//==============================================================================
// Triggers panel
TriggersPanel::TriggersPanel(VoxCueProcessor& p) : Panel("Train triggers"), proc(p), f(p.apvts, *this) {
    minInterval = &f.knob(pid::trigMinInterval, "Retrigger");
    noteLength = &f.knob(pid::trigNoteLength, "Note len");
    minMatch = &f.knob(pid::trigMinMatch, "Min match");
    fixedVel = &f.number(pid::trigFixedVel, "Fixed velocity");
    dynVel = &f.toggle(pid::trigDynVel, "Dynamic velocity");
    styleLabel(hint,
               "Click Train on a pad, make that mouth sound 5-10 times, click Stop. Pads flash when they fire. "
               "Enable TRIGGERS in the header.",
               juce::Justification::centredLeft);
    hint.setMinimumHorizontalScale(1.0f);
    addAndMakeVisible(hint);
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        pads.push_back(std::make_unique<TriggerPad>(proc, s));
        addAndMakeVisible(*pads.back());
    }
    lastFireCount = proc.ui.fireCount.load();
}

void TriggersPanel::resized() {
    auto r = content();
    auto top = r.removeFromTop(78);
    minInterval->setBounds(top.removeFromLeft(80));
    noteLength->setBounds(top.removeFromLeft(80));
    minMatch->setBounds(top.removeFromLeft(80));
    top.removeFromLeft(10);
    auto velCol = top.removeFromLeft(150);
    dynVel->setBounds(velCol.removeFromTop(26));
    fixedVel->setBounds(velCol.removeFromTop(44));
    top.removeFromLeft(10);
    hint.setBounds(top);

    r.removeFromTop(6);
    const int cols = 4, rows = 2;
    const int pw = r.getWidth() / cols, ph = juce::jmin(130, r.getHeight() / rows);
    for (int i = 0; i < int(pads.size()); ++i)
        pads[size_t(i)]->setBounds(r.getX() + (i % cols) * pw, r.getY() + (i / cols) * ph, pw, ph);
}

void TriggersPanel::refresh() {
    const int fc = proc.ui.fireCount.load();
    const bool fired = fc != lastFireCount;
    lastFireCount = fc;
    const int slot = proc.ui.fireSlot.load();
    const float conf = proc.ui.fireConfidence.load();
    for (int i = 0; i < int(pads.size()); ++i) pads[size_t(i)]->refresh(fired && slot == i, conf);
    fixedVel->slider.setEnabled(proc.apvts.getRawParameterValue(pid::trigDynVel)->load() < 0.5f);
}

//==============================================================================
// Expression panel
ExpressionPanel::ExpressionPanel(VoxCueProcessor& p) : Panel("Expression to CC"), proc(p), f(p.apvts, *this) {
    for (auto* m : {&envMeter, &aMeter, &eMeter, &oMeter}) addAndMakeVisible(*m);
    styleLabel(envL, "Level");
    styleLabel(aL, "\"A\"");
    styleLabel(eL, "\"E\"");
    styleLabel(oL, "\"O\"");
    styleLabel(formants, "", juce::Justification::centredLeft);
    for (auto* l : {&envL, &aL, &eL, &oL, &formants}) addAndMakeVisible(*l);

    envOn = &f.toggle(pid::envOn, "Level to CC");
    vowelOn = &f.toggle(pid::vowelOn, "Vowels to CC");
    envCC = &f.number(pid::envCC, "CC");
    ccA = &f.number(pid::ccA, "CC");
    ccE = &f.number(pid::ccE, "CC");
    ccO = &f.number(pid::ccO, "CC");
    for (auto* c : {envCC, ccA, ccE, ccO}) c->slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 40, 18);

    attack = &f.knob(pid::envAttack, "Attack");
    release = &f.knob(pid::envRelease, "Release");
    floorDb = &f.knob(pid::exprFloor, "Floor");
    ceilDb = &f.knob(pid::exprCeil, "Ceiling");
    smoothing = &f.knob(pid::exprSmoothing, "Smoothing");
}

void ExpressionPanel::resized() {
    auto r = content();
    auto knobs = r.removeFromRight(juce::jmin(260, r.getWidth() / 3));
    const int kh = juce::jmin(95, knobs.getHeight() / 3);
    auto k1 = knobs.removeFromTop(kh);
    attack->setBounds(k1.removeFromLeft(k1.getWidth() / 2).reduced(4));
    release->setBounds(k1.reduced(4));
    auto k2 = knobs.removeFromTop(kh);
    floorDb->setBounds(k2.removeFromLeft(k2.getWidth() / 2).reduced(4));
    ceilDb->setBounds(k2.reduced(4));
    smoothing->setBounds(knobs.removeFromTop(kh).withSizeKeepingCentre(knobs.getWidth() / 2, kh).reduced(4));

    auto toggles = r.removeFromTop(26);
    envOn->setBounds(toggles.removeFromLeft(r.getWidth() / 4));
    vowelOn->setBounds(toggles.removeFromLeft(160));
    formants.setBounds(toggles);
    r.removeFromTop(6);

    auto bottom = r.removeFromBottom(64);
    const int cw = r.getWidth() / 4;
    BarMeter* meters[4] = {&envMeter, &aMeter, &eMeter, &oMeter};
    juce::Label* labels[4] = {&envL, &aL, &eL, &oL};
    ControlFactory::Labeled* ccs[4] = {envCC, ccA, ccE, ccO};
    for (int i = 0; i < 4; ++i) {
        auto col = r.removeFromLeft(cw);
        auto bcol = bottom.removeFromLeft(cw).reduced(8, 2);
        meters[i]->setBounds(col.withSizeKeepingCentre(juce::jmin(46, col.getWidth() - 20), col.getHeight()));
        labels[i]->setBounds(bcol.removeFromTop(18));
        ccs[i]->setBounds(bcol.removeFromTop(42).withSizeKeepingCentre(juce::jmin(110, bcol.getWidth()), 42));
    }
}

void ExpressionPanel::refresh() {
    envMeter.setValue(proc.ui.env.load());
    aMeter.setValue(proc.ui.vowelA.load());
    eMeter.setValue(proc.ui.vowelE.load());
    oMeter.setValue(proc.ui.vowelO.load());
    const bool exprOn = proc.apvts.getRawParameterValue(pid::expressionOn)->load() > 0.5f;
    formants.setText(!exprOn ? "Enable EXPRESSION in the header"
                             : (proc.ui.voiced.load() ? "voiced" : "silent / unvoiced"),
                     juce::dontSendNotification);
}

//==============================================================================
// Assign panel
AssignPanel::AssignPanel(VoxCueProcessor& p) : Panel("Assign"), proc(p), f(p.apvts, *this), expression(p) {
    styleLabel(midiCaption, "MIDI CHANNELS", juce::Justification::centredLeft);
    styleLabel(bendCaption, "PITCH BEND", juce::Justification::centredLeft);
    styleLabel(hint, "Set the instrument's bend range to the same value.", juce::Justification::topLeft);
    hint.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&midiCaption, &bendCaption, &hint}) addAndMakeVisible(*l);
    noteCh = &f.number(pid::noteChannel, "Notes + chords");
    trigCh = &f.number(pid::trigChannel, "Triggers");
    exprCh = &f.number(pid::exprChannel, "Expression CCs");
    bendMode = &f.combo(pid::bendMode, "Mode (Exact / Assisted)");
    bendRange = &f.number(pid::bendRange, "Bend range (semitones)");
    addAndMakeVisible(expression);
}

void AssignPanel::resized() {
    auto r = content();
    auto left = r.removeFromLeft(juce::jmin(220, r.getWidth() / 4));
    midiCaption.setBounds(left.removeFromTop(20));
    for (auto* c : {noteCh, trigCh, exprCh}) c->setBounds(left.removeFromTop(46).withTrimmedRight(30));
    left.removeFromTop(10);
    bendCaption.setBounds(left.removeFromTop(20));
    bendMode->setBounds(left.removeFromTop(44).withTrimmedRight(10));
    bendRange->setBounds(left.removeFromTop(46).withTrimmedRight(30));
    hint.setBounds(left.removeFromTop(40).withTrimmedRight(10));
    r.removeFromLeft(8);
    expression.setBounds(r);
}

void AssignPanel::refresh() {
    bendRange->slider.setEnabled(proc.apvts.getRawParameterValue(pid::bendMode)->load() > 0.5f);
    expression.refresh();
}

//==============================================================================
// Settings panel
SettingsPanel::SettingsPanel(VoxCueProcessor& p) : Panel("Settings"), proc(p), f(p.apvts, *this) {
    styleLabel(audioCaption, "AUDIO", juce::Justification::centredLeft);
    styleLabel(pitchCaption, "PITCH DETECTION", juce::Justification::centredLeft);
    styleLabel(trigCaption, "TRIGGER DETECTION", juce::Justification::centredLeft);
    styleLabel(latency, "", juce::Justification::topLeft);
    latency.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&audioCaption, &pitchCaption, &trigCaption, &latency}) addAndMakeVisible(*l);

    monitor = &f.combo(pid::monitor, "Audio output");
    previewLevel = &f.hslider(pid::previewLevel, "Preview synth level");
    gain = &f.hslider(pid::inputGain, "Input gain");
    reportLatency = &f.toggle(pid::reportLatency, "Report latency to host");
    reportLatency->setTooltip("Off (recommended for live playing): the host does not delay-compensate VoxCue. "
                              "On: the host shifts the whole project by the analysis delay.");
    for (auto* l : {previewLevel, gain}) l->label.setJustificationType(juce::Justification::centredLeft);

    noteGate = &f.knob(pid::noteGate, "Gate");
    minConf = &f.knob(pid::minConfidence, "Confidence");
    minNote = &f.knob(pid::minNoteMs, "Min note");
    hyst = &f.knob(pid::hysteresis, "Stickiness");
    hyst->slider.setTooltip("Hysteresis: how far the voice must move before the note changes");
    noteDynVel = &f.toggle(pid::noteDynVel, "Dynamic velocity");
    noteVel = &f.number(pid::noteFixedVel, "Fixed velocity");

    trigSens = &f.knob(pid::trigSensitivity, "Sensitivity");
    trigGate = &f.knob(pid::trigGate, "Gate");
}

void SettingsPanel::resized() {
    auto r = content();
    auto left = r.removeFromLeft(juce::jmin(260, r.getWidth() / 3));
    audioCaption.setBounds(left.removeFromTop(20));
    monitor->setBounds(left.removeFromTop(44).withTrimmedRight(20));
    left.removeFromTop(4);
    previewLevel->setBounds(left.removeFromTop(42).withTrimmedRight(10));
    gain->setBounds(left.removeFromTop(42).withTrimmedRight(10));
    left.removeFromTop(6);
    reportLatency->setBounds(left.removeFromTop(24));
    latency.setBounds(left.removeFromTop(juce::jmin(left.getHeight(), 72)).withTrimmedRight(10));

    r.removeFromLeft(14);
    pitchCaption.setBounds(r.removeFromTop(20));
    auto row = r.removeFromTop(96);
    const int kw = juce::jmin(90, row.getWidth() / 6);
    for (auto* k : {noteGate, minConf, minNote, hyst}) k->setBounds(row.removeFromLeft(kw).reduced(4));
    auto velCol = row.removeFromLeft(160).reduced(6, 4);
    noteDynVel->setBounds(velCol.removeFromTop(26));
    noteVel->setBounds(velCol.removeFromTop(44));

    r.removeFromTop(12);
    trigCaption.setBounds(r.removeFromTop(20));
    auto row2 = r.removeFromTop(96);
    for (auto* k : {trigSens, trigGate}) k->setBounds(row2.removeFromLeft(kw).reduced(4));
}

void SettingsPanel::refresh() {
    const int lat = proc.ui.latency.load();
    const int rep = proc.ui.reportedLatency.load();
    const double sr = proc.ui.sampleRate.load();
    latency.setText("Analysis delay: " + juce::String(lat) + " samples (" + juce::String(1000.0 * lat / sr, 1)
                        + " ms @ " + juce::String(sr / 1000.0, 1) + " kHz).\nReported to host: "
                        + (rep > 0 ? juce::String(rep) + " samples" : juce::String("none (live mode)")) + ".",
                    juce::dontSendNotification);
    noteVel->slider.setEnabled(proc.apvts.getRawParameterValue(pid::noteDynVel)->load() < 0.5f);
    previewLevel->slider.setEnabled(juce::roundToInt(proc.apvts.getRawParameterValue(pid::monitor)->load()) == 2);
}

//==============================================================================
// Profile bar
ProfileBar::ProfileBar(VoxCueProcessor& p) : proc(p) {
    combo.setTextWhenNothingSelected("(no profile)");
    combo.setTooltip("Profiles store everything: key, chords, trained triggers, MIDI mapping, capture settings");
    combo.onChange = [this] { choose(); };
    saveBtn.setTooltip("Save the current settings into this profile");
    saveBtn.onClick = [this] { save(); };
    menuBtn.setTooltip("Save as, duplicate, rename, delete...");
    menuBtn.onClick = [this] { showMenu(); };
    for (auto* c : std::initializer_list<juce::Component*>{&combo, &saveBtn, &menuBtn}) addAndMakeVisible(c);
    refreshList();
}

void ProfileBar::resized() {
    auto r = getLocalBounds();
    menuBtn.setBounds(r.removeFromRight(32).reduced(2));
    saveBtn.setBounds(r.removeFromRight(54).reduced(2));
    combo.setBounds(r.reduced(2));
}

void ProfileBar::refreshList() {
    const auto names = proc.getProfiles().list();
    combo.clear(juce::dontSendNotification);
    combo.addItemList(names, 1);
    shownName = proc.getProfileName();
    const int idx = names.indexOf(shownName);
    if (idx >= 0) combo.setSelectedId(idx + 1, juce::dontSendNotification);
    else combo.setText(shownName, juce::dontSendNotification);
}

void ProfileBar::refresh() {
    if (proc.getProfileName() != shownName) refreshList();
    if (savedFlash > 0 && --savedFlash == 0) saveBtn.setButtonText("Save");
}

void ProfileBar::choose() {
    const int idx = combo.getSelectedItemIndex();
    if (idx < 0) return;
    const auto name = combo.getItemText(idx);
    juce::String err;
    if (!proc.loadProfile(name, &err)) showError(err);
    refreshList();
}

void ProfileBar::save() {
    const auto cur = proc.getProfileName();
    if (cur.isEmpty() || !proc.getProfiles().exists(cur)) {
        promptName("Save profile", proc.getProfiles().uniqueName(cur.isEmpty() ? juce::String("My Profile") : cur),
                   [this](const juce::String& n) { saveAs(n); });
        return;
    }
    saveAs(cur);
}

void ProfileBar::saveAs(const juce::String& name) {
    juce::String err;
    if (!proc.saveProfile(name, &err)) {
        showError(err);
        return;
    }
    refreshList();
    saveBtn.setButtonText("Saved");
    savedFlash = 30;
}

void ProfileBar::showMenu() {
    const auto cur = proc.getProfileName();
    const bool exists = cur.isNotEmpty() && proc.getProfiles().exists(cur);
    juce::PopupMenu m;
    m.addItem(1, "Save as...");
    m.addItem(2, "Duplicate", exists);
    m.addItem(3, "Rename...", exists);
    m.addItem(4, "Delete", exists);
    m.addSeparator();
    m.addItem(5, "Show profiles folder");
    m.addItem(6, "Restore factory profiles");
    m.addItem(7, "Refresh list");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuBtn), [safe = safeThis](int result) {
        if (safe != nullptr) safe->menuResult(result);
    });
}

void ProfileBar::menuResult(int result) {
    auto& pm = proc.getProfiles();
    const auto cur = proc.getProfileName();
    switch (result) {
        case 1:
            promptName("Save profile as", pm.uniqueName(cur.isEmpty() ? juce::String("My Profile") : cur),
                       [this](const juce::String& n) {
                           if (proc.getProfiles().exists(n) && n != proc.getProfileName()) {
                               auto opts = juce::MessageBoxOptions::makeOptionsOkCancel(
                                   juce::MessageBoxIconType::QuestionIcon, "Overwrite profile",
                                   "A profile called \"" + n + "\" already exists. Replace it?", "Replace", "Cancel",
                                   this);
                               juce::AlertWindow::showAsync(opts, [safe = safeThis, n](int r) {
                                   if (r == 1 && safe != nullptr) safe->saveAs(n);
                               });
                           } else {
                               saveAs(n);
                           }
                       });
            break;
        case 2: saveAs(pm.uniqueName(cur + " copy")); break;   // edit a copy, the original stays untouched
        case 3:
            promptName("Rename profile", cur, [this, cur](const juce::String& n) {
                juce::String err;
                if (!proc.getProfiles().rename(cur, n, &err)) return showError(err);
                proc.setProfileName(ProfileManager::sanitise(n));
                refreshList();
            });
            break;
        case 4: {
            auto opts = juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::WarningIcon,
                                                                     "Delete profile",
                                                                     "Delete \"" + cur + "\"? This cannot be undone.",
                                                                     "Delete", "Cancel", this);
            juce::AlertWindow::showAsync(opts, [safe = safeThis, cur](int r) {
                if (r != 1 || safe == nullptr) return;
                safe->proc.getProfiles().remove(cur);
                safe->proc.setProfileName({});
                safe->refreshList();
            });
            break;
        }
        case 5:
            pm.directory().createDirectory();
            pm.directory().revealToUser();
            break;
        case 6:
            proc.ensureFactoryProfiles(true);
            refreshList();
            break;
        case 7: refreshList(); break;
        default: break;
    }
}

void ProfileBar::promptName(const juce::String& title, const juce::String& initial,
                            std::function<void(const juce::String&)> onOk) {
    auto* w = new juce::AlertWindow(title, "Profile name:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", initial);
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe = safeThis, w, onOk](int r) {
                           if (r != 1 || safe == nullptr) return;
                           const auto name = ProfileManager::sanitise(w->getTextEditorContents("name"));
                           if (name.isEmpty()) return safe->showError("Please enter a profile name.");
                           onOk(name);
                       }),
                       true);
}

void ProfileBar::showError(const juce::String& message) {
    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon,
                                                                         "VoxCue profiles", message, "OK", this),
                                 nullptr);
}

//==============================================================================
// Editor
VoxCueEditor::VoxCueEditor(VoxCueProcessor& p)
    : AudioProcessorEditor(p), proc(p), f(p.apvts, *this), profileBar(p) {
    setLookAndFeel(&lnf);

    title.setText("VoxCue", juce::dontSendNotification);
    title.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    title.setColour(juce::Label::textColourId, colours::accent);
    addAndMakeVisible(title);

    pitchBtn = &f.modeButton(pid::pitchOn, "PITCH");
    trigBtn = &f.modeButton(pid::triggersOn, "TRIGGERS");
    exprBtn = &f.modeButton(pid::expressionOn, "EXPRESSION");

    proc.ensureFactoryProfiles();   // first run: write the factory profiles
    profileBar.refreshList();
    addAndMakeVisible(profileBar);

    addAndMakeVisible(inputMeter);
    inputMeter.setTooltip("Input level (adjust on the Play tab)");
    styleLabel(levelLabel, "", juce::Justification::centredLeft);
    addAndMakeVisible(levelLabel);

    panic.setTooltip("Send All Notes Off on every VoxCue channel");
    panic.onClick = [this] { proc.requestPanic(); };
    addAndMakeVisible(panic);

    playPanel = new PlayPanel(proc);
    triggersPanel = new TriggersPanel(proc);
    chordsPanel = new ChordsPanel(proc);
    assignPanel = new AssignPanel(proc);
    capturePanel = new CapturePanel(proc);
    settingsPanel = new SettingsPanel(proc);
    const auto tabBg = colours::background;
    tabs.addTab("Play", tabBg, playPanel, true);
    tabs.addTab("Train", tabBg, triggersPanel, true);
    tabs.addTab("Chords", tabBg, chordsPanel, true);
    tabs.addTab("Assign", tabBg, assignPanel, true);
    tabs.addTab("Capture", tabBg, capturePanel, true);
    tabs.addTab("Settings", tabBg, settingsPanel, true);
    tabs.setTabBarDepth(30);
    tabs.setOutline(0);
    addAndMakeVisible(tabs);

    setResizable(true, true);
    setResizeLimits(820, 520, 1800, 1200);
    setSize(900, 560);
    startTimerHz(30);
}

VoxCueEditor::~VoxCueEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void VoxCueEditor::paint(juce::Graphics& g) {
    g.fillAll(colours::background);
    g.setColour(colours::panelEdge);
    g.drawHorizontalLine(52, 0.0f, float(getWidth()));
}

void VoxCueEditor::resized() {
    auto r = getLocalBounds();
    auto header = r.removeFromTop(52).reduced(10, 8);
    title.setBounds(header.removeFromLeft(92));
    const int bw = juce::jmin(100, header.getWidth() / 9);
    for (auto* b : {pitchBtn, trigBtn, exprBtn}) b->setBounds(header.removeFromLeft(bw).reduced(3, 2));
    header.removeFromLeft(10);
    panic.setBounds(header.removeFromRight(60).reduced(2));
    header.removeFromRight(8);
    const int profW = juce::jlimit(200, 380, header.getWidth() - 110);
    profileBar.setBounds(header.removeFromLeft(profW).withSizeKeepingCentre(profW, 32));
    header.removeFromLeft(12);
    levelLabel.setBounds(header.removeFromBottom(12));
    inputMeter.setBounds(header.reduced(0, 4));

    tabs.setBounds(r.reduced(6));
}

void VoxCueEditor::timerCallback() {
    const float db = proc.ui.levelDb.load();
    inputMeter.setValue(juce::jmap(juce::jlimit(-60.0f, 0.0f, db), -60.0f, 0.0f, 0.0f, 1.0f));
    levelLabel.setText(db <= -119.0f ? juce::String("-inf dB") : juce::String(db, 1) + " dB",
                       juce::dontSendNotification);
    profileBar.refresh();

    // Refresh only what's visible.
    switch (tabs.getCurrentTabIndex()) {
        case 0: playPanel->refresh(); break;
        case 1: triggersPanel->refresh(); break;
        case 2: chordsPanel->refresh(); break;
        case 3: assignPanel->refresh(); break;
        case 4: capturePanel->refresh(); break;
        case 5: settingsPanel->refresh(); break;
        default: break;
    }
}

} // namespace voxcue
