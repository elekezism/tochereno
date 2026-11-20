#include "PluginEditor.h"
#include "CaptureView.h"
#include "LearnContent.h"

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

juce::Font VoxLookAndFeel::getTabButtonFont(juce::TabBarButton&, float height) {
    return juce::Font(juce::FontOptions(juce::jmin(14.0f, height * 0.5f)));
}

int VoxLookAndFeel::getTabButtonBestWidth(juce::TabBarButton& b, int tabDepth) {
    const auto font = getTabButtonFont(b, float(tabDepth));
    const int textW = juce::GlyphArrangement::getStringWidthInt(font, b.getButtonText().trim());
    return juce::jlimit(56, 140, textW + 30);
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
bool paramOn(VoxCueProcessor& p, const juce::String& id) { return p.param(id) >= 0.5f; }
int paramInt(VoxCueProcessor& p, const juce::String& id) { return juce::roundToInt(p.param(id)); }
juce::String percent(float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; }
const juce::String kDash = juce::String::fromUTF8(" \xe2\x80\x93 ");
} // namespace

KeyboardStrip::KeyboardStrip() { setRepaintsOnMouseActivity(false); }

void KeyboardStrip::setRange(int lo, int hi) {
    lowest = lo;
    highest = hi;
    repaint();
}

void KeyboardStrip::setState(uint16_t m, int r, bool lock, int n, float p, uint16_t coll) {
    if (m == mask && r == root && lock == keyLock && n == note && coll == collected && std::abs(p - pitch) < 0.01f)
        return;
    mask = m;
    root = r;
    keyLock = lock;
    note = n;
    pitch = p;
    collected = coll;
    repaint();
}

int KeyboardStrip::whitesBelow(int n) const {
    int w = 0;
    for (int k = lowest; k < n; ++k) w += isBlackKey(k) ? 0 : 1;
    return w;
}

juce::Rectangle<float> KeyboardStrip::keyRect(int n) const {
    const float ww = float(getWidth()) / float(juce::jmax(1, whitesBelow(highest + 1)));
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

int KeyboardStrip::noteAt(juce::Point<float> p) const {
    for (int n = lowest; n <= highest; ++n)   // black keys sit on top
        if (isBlackKey(n) && keyRect(n).contains(p)) return n;
    for (int n = lowest; n <= highest; ++n)
        if (!isBlackKey(n) && keyRect(n).contains(p)) return n;
    return -1;
}

void KeyboardStrip::mouseDown(const juce::MouseEvent& e) {
    if (!onToggle) return;
    const int n = noteAt(e.position);
    if (n >= 0) onToggle(((n % 12) + 12) % 12);
}

void KeyboardStrip::paint(juce::Graphics& g) {
    const juce::Colour whiteBase{0xffd9dde4}, whiteOut{0xff9ea4ae}, blackBase{0xff1c1f25};
    for (int pass = 0; pass < 2; ++pass) {   // whites first, then blacks on top
        for (int n = lowest; n <= highest; ++n) {
            if (isBlackKey(n) != (pass == 1)) continue;
            const int pc = ((n % 12) + 12) % 12;
            const auto r = keyRect(n).reduced(pass == 0 ? 0.5f : 0.0f, 0.0f);
            const bool in = ((mask >> pc) & 1u) != 0;
            juce::Colour c;
            if (pass == 0) c = in ? whiteBase.interpolatedWith(colours::accent, 0.28f) : (keyLock ? whiteOut : whiteBase);
            else c = in ? blackBase.interpolatedWith(colours::accent, 0.45f) : blackBase;
            if (n == note) c = pass == 0 ? colours::accent : colours::accent.brighter(0.2f);
            g.setColour(c);
            g.fillRoundedRectangle(r.withTrimmedTop(-3.0f), 3.0f);
            g.setColour(colours::background.withAlpha(0.6f));
            g.drawRoundedRectangle(r.withTrimmedTop(-3.0f), 3.0f, 1.0f);
            const float d = juce::jmin(7.0f, r.getWidth() * 0.4f);
            if (pc == root) {   // key root marker
                g.setColour(colours::accent2);
                g.fillEllipse(r.getCentreX() - d * 0.5f, r.getBottom() - d - (pass == 0 ? 16.0f : 4.0f), d, d);
            }
            if ((collected >> pc) & 1u) {   // sing in notes: heard pitch classes
                g.setColour(colours::warn);
                g.drawEllipse(r.getCentreX() - d * 0.7f, r.getY() + (pass == 0 ? r.getHeight() * 0.62f : 6.0f), d * 1.4f,
                              d * 1.4f, 2.0f);
            }
            if (pass == 0 && pc == 0 && r.getWidth() > 12.0f) {
                g.setColour(n == note ? colours::background : juce::Colour(0xff4a505a));
                g.setFont(juce::Font(juce::FontOptions(juce::jmin(11.0f, r.getWidth() * 0.5f))));
                g.drawText(midiNoteName(n), r.withTrimmedBottom(1.0f).removeFromBottom(13.0f),
                           juce::Justification::centred);
            }
        }
    }
    if (pitch > float(lowest) && pitch < float(highest)) {   // sung pitch marker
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
    const bool trigOn = paramOn(proc, pid::triggersOn);
    for (int i = 0; i < n; ++i) {
        auto r = juce::Rectangle<float>(float(i) * w, 0.0f, w, float(getHeight())).reduced(3.0f);
        const bool trained = proc.ui.examples[size_t(i)].load() > 0;
        const bool on = paramOn(proc, pid::slotOn(i));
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
// Key view helpers
uint16_t KeyView::mask(VoxCueProcessor& p) {
    if (paramOn(p, pid::autoKey) && !p.ui.keyLocked.load()) return vox::kChromaticMask;   // still listening
    return logic::activeMask(paramInt(p, pid::scale), paramInt(p, pid::root), paramInt(p, pid::customMask));
}

int KeyView::root(VoxCueProcessor& p) { return juce::jlimit(0, 11, paramInt(p, pid::root)); }

juce::String KeyView::status(VoxCueProcessor& p) {
    if (!paramOn(p, pid::autoKey)) return {};
    const auto name = logic::keyName(p.ui.keyRoot.load(), p.ui.keyScale.load());
    const float conf = p.ui.keyConfidence.load();
    if (p.ui.keyLocked.load()) return "Key locked: " + name + "  (" + percent(conf) + ")";
    const int heard = p.ui.keyNotes.load();
    if (heard == 0) return "Detecting key... sing your melody a couple of times";
    return "Listening: " + juce::String(heard) + " notes, best " + name + " (" + percent(conf) + ")";
}

//==============================================================================
// Play panel
PlayPanel::PlayPanel(VoxCueProcessor& p) : Panel("Play"), proc(p), f(p.apvts, *this), lamps(p) {
    addAndMakeVisible(noteDisplay);
    addAndMakeVisible(keyboard);
    addAndMakeVisible(lamps);
    keyboard.setTooltip("Click a key to add or remove that note (switches the scale to Custom)");
    keyboard.onToggle = [this](int pc) { proc.toggleCustomNote(pc); };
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
    stickiness = &f.knob(pid::stickiness, "Stickiness");
    stickiness->slider.setTooltip("High: notes hold steady but are harder to leave. Low: very responsive but jittery.");
    voiceRange = &f.combo(pid::voiceRange, "Voice range");
    for (int i = 0; i < vox::kNumVoiceRanges; ++i)
        voiceRange->combo.changeItemText(i + 1, logic::voiceRangeDescription(i));
    voiceRange->combo.setTooltip("The range you sing (or play) in. Higher ranges use a shorter analysis window, so notes "
                                 "arrive sooner. Instrument: guitar, bass and other monophonic instruments.");
    styleLabel(rangeInfo, "", juce::Justification::topLeft);
    rangeInfo.setMinimumHorizontalScale(0.85f);
    addAndMakeVisible(rangeInfo);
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
    // Knobs on top; the voice range menu and its latency read-out sit right under Stickiness.
    const int below = 4 + 46 + 30;
    const int knob = juce::jmax(60, juce::jmin(c3.getHeight() - below, c3.getWidth() / 2, 140));
    auto kr = c3.removeFromTop(knob);
    gain->setBounds(kr.removeFromLeft(kr.getWidth() / 2).withSizeKeepingCentre(knob, knob));
    stickiness->setBounds(kr.withSizeKeepingCentre(knob, knob));
    c3.removeFromTop(4);
    voiceRange->setBounds(c3.removeFromTop(46));
    rangeInfo.setBounds(c3.removeFromTop(30));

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

    const bool autoK = paramOn(proc, pid::autoKey);
    key->combo.setEnabled(!autoK);
    scale->combo.setEnabled(!autoK);
    stickiness->slider.setEnabled(!paramOn(proc, pid::pitchAdvanced));
    {
        const int range = paramInt(proc, pid::voiceRange);
        const double sr = proc.ui.sampleRate.load();
        juce::String info = "Analysis " + juce::String(logic::voiceRangeLatencyMs(range, sr), 1) + " ms";
        if (paramOn(proc, pid::reportLatency)) info << " (reported)";
        const float suggested = vox::Engine::defaultStickiness(logic::voiceRangeFromParam(range));
        const bool instrument = logic::voiceRangeFromParam(range) == vox::VoiceRange::Instrument;
        if (instrument && !paramOn(proc, pid::pitchAdvanced)) {
            if (std::abs(proc.param(pid::stickiness) - suggested) > 0.005f)
                info << "\nTip: Stickiness " << percent(suggested) << " suits instruments";
            else
                info << "\nStickiness set for instruments";
        }
        rangeInfo.setText(info, juce::dontSendNotification);
    }
    keyboard.setState(KeyView::mask(proc), KeyView::root(proc), paramOn(proc, pid::keyLock), note,
                      proc.ui.voiced.load() || note >= 0 ? pitch : 0.0f,
                      proc.isCollecting() ? uint16_t(proc.ui.collectedMask.load()) : uint16_t(0));

    juce::String txt = KeyView::status(proc);
    if (txt.isEmpty() && proc.isCollecting()) txt = "Sing in notes: listening (Key tab)";
    detectedKey.setText(txt, juce::dontSendNotification);
    detectedKey.setColour(juce::Label::textColourId, proc.ui.keyLocked.load() ? colours::accent : colours::dim);
}

//==============================================================================
// Key panel
KeyPanel::KeyPanel(VoxCueProcessor& p) : Panel("Key"), proc(p), f(p.apvts, *this) {
    styleLabel(manualCaption, "KEY & SCALE", juce::Justification::centredLeft);
    styleLabel(singCaption, "SING IN NOTES", juce::Justification::centredLeft);
    styleLabel(autoCaption, "AUTO KEY DETECT", juce::Justification::centredLeft);
    styleLabel(keyboardCaption, "Click keys to add or remove notes (makes a Custom scale). Orange dot = root, "
                                "red ring = note heard while singing in notes.",
               juce::Justification::centredLeft);
    for (auto* l : {&notesInfo, &chordsWarning, &collected, &suggestion, &autoStatus}) {
        styleLabel(*l, "", juce::Justification::topLeft);
        l->setMinimumHorizontalScale(1.0f);
    }
    chordsWarning.setColour(juce::Label::textColourId, colours::warn);
    for (auto* l : {&manualCaption, &singCaption, &autoCaption, &keyboardCaption, &notesInfo, &chordsWarning,
                    &collected, &suggestion, &autoStatus})
        addAndMakeVisible(*l);

    key = &f.combo(pid::root, "Key (root)");
    scale = &f.combo(pid::scale, "Scale");
    keyLock = &f.toggle(pid::keyLock, "Key lock (snap to scale)");
    autoKey = &f.toggle(pid::autoKey, "Auto-detect key");
    threshold = &f.knob(pid::autoKeyThreshold, "Lock threshold");
    threshold->slider.setTooltip("Confidence needed before the detected key locks");

    singBtn.setClickingTogglesState(false);
    singBtn.setTooltip("Sing your melody; every note you use becomes part of the allowed set");
    singBtn.onClick = [this] {
        if (proc.isCollecting()) proc.stopCollecting();
        else proc.startCollecting();
    };
    applyBtn.setTooltip("Use the notes you sang as a Custom scale (root = the most-sung suggested key)");
    applyBtn.onClick = [this] { proc.requestApplyCollected(); };
    redetect.setTooltip("Forget the detected key and listen again");
    redetect.onClick = [this] { proc.requestRedetectKey(); };
    for (auto* b : {&singBtn, &applyBtn, &redetect}) addAndMakeVisible(*b);

    keyboard.setRange(48, 83);   // three octaves (FL: C4 .. B6)
    keyboard.onToggle = [this](int pc) { proc.toggleCustomNote(pc); };
    addAndMakeVisible(keyboard);
    lastApplied = proc.ui.collectApplied.load();
}

void KeyPanel::resized() {
    auto r = content();
    auto top = r.removeFromTop(juce::jmin(240, r.getHeight() * 3 / 5));
    const int cw = top.getWidth() / 3;
    auto c1 = top.removeFromLeft(cw).withTrimmedRight(16);
    auto c2 = top.removeFromLeft(cw).withTrimmedRight(16);
    auto c3 = top;

    manualCaption.setBounds(c1.removeFromTop(18));
    key->setBounds(c1.removeFromTop(46));
    scale->setBounds(c1.removeFromTop(46));
    keyLock->setBounds(c1.removeFromTop(24));
    notesInfo.setBounds(c1.removeFromTop(34));
    chordsWarning.setBounds(c1.removeFromTop(36));

    singCaption.setBounds(c2.removeFromTop(18));
    c2.removeFromTop(6);
    singBtn.setBounds(c2.removeFromTop(30));
    c2.removeFromTop(6);
    collected.setBounds(c2.removeFromTop(36));
    suggestion.setBounds(c2.removeFromTop(36));
    applyBtn.setBounds(c2.removeFromTop(30).withTrimmedRight(c2.getWidth() / 3));

    autoCaption.setBounds(c3.removeFromTop(18));
    auto row = c3.removeFromTop(26);
    autoKey->setBounds(row.removeFromLeft(row.getWidth() * 3 / 5));
    redetect.setBounds(row.reduced(0, 1));
    autoStatus.setBounds(c3.removeFromTop(52));
    const int k = juce::jmin(100, c3.getHeight());
    threshold->setBounds(c3.removeFromTop(k).withSizeKeepingCentre(100, k));

    r.removeFromTop(6);
    keyboardCaption.setBounds(r.removeFromTop(18));
    keyboard.setBounds(r.withTrimmedTop(2));
}

void KeyPanel::refresh() {
    const bool autoK = paramOn(proc, pid::autoKey);
    key->combo.setEnabled(!autoK);
    scale->combo.setEnabled(!autoK);
    redetect.setEnabled(autoK);
    threshold->slider.setEnabled(autoK);

    const int sc = paramInt(proc, pid::scale), root = paramInt(proc, pid::root), cm = paramInt(proc, pid::customMask);
    const uint16_t mask = logic::activeMask(sc, root, cm);
    notesInfo.setText("Notes (" + juce::String(vox::maskSize(mask)) + "): " + logic::maskNoteNames(mask),
                      juce::dontSendNotification);
    vox::Scale chordSc;
    int chordRoot = 0;
    const bool chordsOk = logic::chordScale(sc, root, cm, chordSc, chordRoot);
    if (!chordsOk) chordsWarning.setText("Chords unavailable for this custom scale (it matches no built-in scale).",
                                         juce::dontSendNotification);
    else chordsWarning.setText("", juce::dontSendNotification);
    if (chordsOk && logic::isCustom(sc) && cm != 0) {
        chordsWarning.setColour(juce::Label::textColourId, colours::dim);
        chordsWarning.setText("Custom scale = " + logic::keyName(chordRoot, int(chordSc)) + " (chords available)",
                              juce::dontSendNotification);
    } else {
        chordsWarning.setColour(juce::Label::textColourId, colours::warn);
    }

    const bool coll = proc.isCollecting();
    singBtn.setButtonText(coll ? "Stop listening" : "Sing in notes");
    singBtn.setToggleState(coll, juce::dontSendNotification);
    singBtn.setColour(juce::TextButton::buttonColourId, coll ? colours::accent2.darker(0.4f) : colours::control);
    const uint16_t heard = uint16_t(proc.ui.collectedMask.load());
    if (coll || heard != 0) {
        collected.setText("Heard (" + juce::String(vox::maskSize(heard)) + "): "
                              + (heard ? logic::maskNoteNames(heard) : juce::String("nothing yet - sing")),
                          juce::dontSendNotification);
        int sr = 0, dist = 0;
        vox::Scale ss = vox::Scale::Major;
        proc.collectorSuggestion(sr, ss, dist);
        suggestion.setText(heard ? "Suggested key: " + logic::keyName(sr, int(ss))
                                       + (dist == 0 ? juce::String(" (exact)")
                                                    : " (" + juce::String(dist) + (dist == 1 ? " note differs)" : " notes differ)"))
                                 : juce::String(),
                           juce::dontSendNotification);
    } else {
        collected.setText("Click, then sing your melody. The notes you use become the scale.", juce::dontSendNotification);
        suggestion.setText("", juce::dontSendNotification);
    }
    applyBtn.setEnabled(heard != 0);
    applyBtn.setColour(juce::TextButton::buttonColourId, heard != 0 ? colours::accent.darker(0.5f) : colours::control);
    applyBtn.setColour(juce::TextButton::textColourOffId, heard != 0 ? colours::text : colours::dim);

    const int applied = proc.ui.collectApplied.load();
    if (applied != lastApplied) {
        lastApplied = applied;
        applyMessage = proc.ui.collectAppliedOk.load() ? "Applied: custom scale from your notes"
                                                       : "No notes collected yet";
        applyMessageTicks = 90;
    }
    if (applyMessageTicks > 0) {
        --applyMessageTicks;
        suggestion.setText(applyMessage, juce::dontSendNotification);
    }

    juce::String st = KeyView::status(proc);
    if (!autoK) st = "Off. Turn on to let VoxCue find the key while you sing; it locks once it is confident.";
    autoStatus.setText(st, juce::dontSendNotification);
    autoStatus.setColour(juce::Label::textColourId, proc.ui.keyLocked.load() && autoK ? colours::accent : colours::dim);

    keyboard.setState(KeyView::mask(proc), KeyView::root(proc), paramOn(proc, pid::keyLock), proc.ui.note.load(),
                      proc.ui.pitch.load(), coll ? heard : uint16_t(0));
}

//==============================================================================
// Chords panel
ChordsPanel::ChordsPanel(VoxCueProcessor& p) : Panel("Chords"), proc(p), f(p.apvts, *this) {
    chordsOn = &f.toggle(pid::chordsOn, "Chords on");
    preset = &f.combo(pid::chordPreset, "Preset");
    preset->combo.setTooltip("Fills the seven degrees; editing a degree switches to Custom");
    voicing = &f.combo(pid::voicing, "Voicing");
    voicing->combo.setTooltip("Block: close position. Cluster: tight with the 2nd. Spread: over four octaves.");
    inversion = &f.number(pid::inversion, "Inversion");
    rootBass = &f.toggle(pid::rootBass, "Root bass");
    rootBass->setTooltip("Add the chord root an octave below the chord");
    follow = &f.toggle(pid::chordFollow, "Follow voice");
    follow->setTooltip("On: the chord follows the octave you sing in. Off: chords stay in a fixed octave.");
    octave = &f.number(pid::chordOctave, "Octave (C4 = 60)");
    channel = &f.number(pid::chordChannel, "Chord channel");
    channel->slider.textFromValueFunction = [](double v) {
        return juce::roundToInt(v) == 0 ? juce::String("Notes") : juce::String(juce::roundToInt(v));
    };
    channel->slider.updateText();
    channel->slider.setTooltip("0 = same channel as the melody notes");
    melody = &f.toggle(pid::chordMelody, "Melody note too");
    melody->setTooltip("With chords on their own channel, also play the sung note on the note channel");
    for (int d = 0; d < 7; ++d) degree[d] = &f.combo(pid::degree(d), "");
    styleLabel(chordCaption, "CHORD PER SCALE DEGREE", juce::Justification::centredLeft);
    styleLabel(keyInfo, "", juce::Justification::centredRight);
    styleLabel(warning, "", juce::Justification::centredLeft);
    warning.setColour(juce::Label::textColourId, colours::warn);
    styleLabel(hint,
               "Every sung note plays the chord of its scale degree in the key from the Key tab. Auto = the key's "
               "own (diatonic) triad, Auto 7th = its seventh chord. With a chord channel set, chords go to that "
               "channel (point a second instrument at it); the Capture tab's Chords mode records it.",
               juce::Justification::topLeft);
    hint.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&chordCaption, &keyInfo, &warning, &hint}) addAndMakeVisible(*l);
}

void ChordsPanel::resized() {
    auto r = content();
    auto row = r.removeFromTop(48);
    auto toggleAt = [](juce::Rectangle<int> b) { return b.withTrimmedTop(18).withHeight(26); };
    chordsOn->setBounds(toggleAt(row.removeFromLeft(110)));
    preset->setBounds(row.removeFromLeft(150).reduced(4, 0));
    voicing->setBounds(row.removeFromLeft(120).reduced(4, 0));
    inversion->setBounds(row.removeFromLeft(120).reduced(4, 0));
    row.removeFromLeft(8);
    rootBass->setBounds(toggleAt(row.removeFromLeft(110)));
    keyInfo.setBounds(row.withTrimmedTop(18));

    r.removeFromTop(8);
    auto row2 = r.removeFromTop(48);
    channel->setBounds(row2.removeFromLeft(140).reduced(4, 0));
    row2.removeFromLeft(4);
    melody->setBounds(toggleAt(row2.removeFromLeft(150)));
    row2.removeFromLeft(24);
    follow->setBounds(toggleAt(row2.removeFromLeft(120)));
    octave->setBounds(row2.removeFromLeft(140).reduced(4, 0));

    r.removeFromTop(14);
    chordCaption.setBounds(r.removeFromTop(18));
    auto degRow = r.removeFromTop(50);
    const int dw = degRow.getWidth() / 7;
    for (int d = 0; d < 7; ++d) degree[d]->setBounds(degRow.removeFromLeft(dw).reduced(3, 0), 18);
    r.removeFromTop(8);
    warning.setBounds(r.removeFromTop(20));
    r.removeFromTop(4);
    hint.setBounds(r.removeFromTop(60));
}

void ChordsPanel::refresh() {
    const bool chords = paramOn(proc, pid::chordsOn);
    const int root = paramInt(proc, pid::root), sc = paramInt(proc, pid::scale), cm = paramInt(proc, pid::customMask);
    vox::Scale chordSc = vox::Scale::Chromatic;
    int chordRoot = 0;
    const bool available = logic::chordScale(sc, root, cm, chordSc, chordRoot);
    for (auto* d : degree) d->combo.setEnabled(chords && available);
    for (auto* c : {preset, voicing}) c->combo.setEnabled(chords && available);
    inversion->slider.setEnabled(chords && paramInt(proc, pid::voicing) != int(vox::Voicing::Cluster));
    for (auto* t : {rootBass, follow, melody}) t->setEnabled(chords);
    octave->slider.setEnabled(chords);
    octave->slider.setVisible(!paramOn(proc, pid::chordFollow));
    octave->label.setVisible(octave->slider.isVisible());
    channel->slider.setEnabled(chords);
    melody->setEnabled(chords && paramInt(proc, pid::chordChannel) != 0
                       && paramInt(proc, pid::chordChannel) != paramInt(proc, pid::noteChannel));

    warning.setText(!available ? juce::String("Chords unavailable for this custom scale - add or remove notes on the "
                                              "Key tab until it matches a built-in scale.")
                               : (!chords ? juce::String("Chords are off (switch on above or on the Play tab).")
                                          : juce::String()),
                    juce::dontSendNotification);

    int deg[7];
    bool same = root == lastRoot && sc == lastScale && cm == lastMask;
    for (int d = 0; d < 7; ++d) {
        deg[d] = paramInt(proc, pid::degree(d));
        same = same && deg[d] == lastDeg[d];
    }
    if (same) return;
    lastRoot = root;
    lastScale = sc;
    lastMask = cm;
    std::copy(deg, deg + 7, lastDeg);
    for (int d = 0; d < 7; ++d) {
        const auto q = vox::ChordQuality(juce::jlimit(0, int(vox::ChordQuality::Count) - 1, deg[d]));
        degree[d]->label.setText(available ? logic::chordDegreeLabel(d, chordRoot, chordSc, q) : juce::String("-"),
                                 juce::dontSendNotification);
    }
    keyInfo.setText("Key: " + logic::keyName(available ? chordRoot : root, available ? int(chordSc) : sc),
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
    styleLabel(badge, "RETRAIN", juce::Justification::centredRight);
    badge.setColour(juce::Label::textColourId, colours::accent2);
    badge.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    badge.setTooltip("These examples were recorded with another trigger window: train this pad again");
    addChildComponent(badge);

    note = &f.number(pid::slotNote(slot), "");
    showNoteNames(note->slider);
    note->label.setVisible(false);
    note->slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 44, 18);
    note->slider.setTooltip("MIDI note this pad sends");
    enabled = &f.toggle(pid::slotOn(slot), "");
    enabled->setTooltip("Enable this slot");
    dynVel = &f.toggle(pid::slotDynVel(slot), "Dyn");
    dynVel->setTooltip("Dynamic velocity: follows how hard you make the sound. Off: fixed velocity.");
    vel = &f.number(pid::slotVel(slot), "");
    vel->label.setVisible(false);
    vel->slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 30, 18);
    vel->slider.setTooltip("Fixed velocity (used when Dyn is off)");

    train.setTooltip("Arm training: make the sound repeatedly; it stops by itself after the pass");
    train.onClick = [this] { proc.requestArmTraining(training ? -1 : slot); };
    clear.setTooltip("Forget all training examples for this slot");
    clear.onClick = [this] {
        if (training) proc.requestArmTraining(-1);
        proc.requestClearSlot(slot);
    };
    addAndMakeVisible(train);
    addAndMakeVisible(clear);
    consistency.setTooltip("Consistency: how alike this pad's examples are");
    addAndMakeVisible(consistency);
    styleLabel(info, "", juce::Justification::centredLeft);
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
    badge.setBounds(top.removeFromRight(60));
    name.setBounds(top);
    r.removeFromTop(4);
    auto noteRow = r.removeFromTop(24);
    note->slider.setBounds(noteRow.removeFromLeft(juce::jmin(120, noteRow.getWidth())));
    r.removeFromTop(4);
    auto velRow = r.removeFromTop(24);
    dynVel->setBounds(velRow.removeFromLeft(56));
    vel->slider.setBounds(velRow.removeFromLeft(juce::jmin(104, velRow.getWidth())));
    r.removeFromTop(6);
    auto btns = r.removeFromTop(26);
    train.setBounds(btns.removeFromLeft(btns.getWidth() * 3 / 5).withTrimmedRight(4));
    clear.setBounds(btns);
    r.removeFromTop(6);
    consistency.setBounds(r.removeFromTop(8));
    r.removeFromTop(2);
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
    const int perPass = paramInt(proc, pid::trigPerPass);
    train.setButtonText(nowTraining ? "Stop " + juce::String(proc.ui.examplesThisPass.load()) + "/" + juce::String(perPass)
                                    : "Train (" + juce::String(ex) + ")");
    train.setToggleState(nowTraining, juce::dontSendNotification);
    train.setColour(juce::TextButton::buttonColourId, nowTraining ? colours::accent2.darker(0.4f) : colours::control);
    if (training != nowTraining) repaint();
    training = nowTraining;
    vel->slider.setEnabled(!paramOn(proc, pid::slotDynVel(slot)) || !paramOn(proc, pid::trigDynVel));

    if (!name.isBeingEdited()) {
        const auto n = proc.getSlotName(slot);
        if (n != name.getText()) name.setText(n, juce::dontSendNotification);
    }
    const bool retrain = proc.ui.needsRetrain[size_t(slot)].load();
    badge.setVisible(retrain);
    const float cons = proc.ui.consistency[size_t(slot)].load();
    consistency.setValue(ex >= 2 ? cons : 0.0f);
    consistency.setBarColour(cons < 0.5f ? colours::accent2 : colours::accent);
    const int other = proc.ui.confusedWith[size_t(slot)].load();
    const float conf = proc.ui.confusion[size_t(slot)].load();
    juce::String txt;
    bool warn = false;
    if (ex == 0) txt = "untrained";
    else if (retrain) { txt = "retrain needed (window changed)"; warn = true; }
    else if (other >= 0 && conf > 0.5f) {
        txt = "confused with " + proc.getSlotName(other) + " (" + percent(conf) + ")";
        warn = true;
    } else {
        txt = (ex >= 2 ? "consistency " + percent(cons) : juce::String("1 example"));
        if (lastConf > 0.0f) txt << "  match " << percent(lastConf);
    }
    info.setText(txt, juce::dontSendNotification);
    info.setColour(juce::Label::textColourId, warn ? colours::warn : colours::dim);
    if (flash > 0.01f || fired) repaint();
}

//==============================================================================
// Triggers panel
TriggersPanel::TriggersPanel(VoxCueProcessor& p) : Panel("Train triggers"), proc(p), f(p.apvts, *this) {
    minInterval = &f.knob(pid::trigMinInterval, "Retrigger");
    noteLength = &f.knob(pid::trigNoteLength, "Note len");
    minMatch = &f.knob(pid::trigMinMatch, "Min match");
    window = &f.knob(pid::trigWindow, "Window");
    window->slider.setTooltip("Analysis window = trigger latency. Longer is more accurate; changing it needs retraining.");
    perPass = &f.number(pid::trigPerPass, "Per pass");
    perPass->slider.setTooltip("Examples recorded per training pass (then it stops by itself)");
    fixedVel = &f.number(pid::trigFixedVel, "Fixed velocity");
    dynVel = &f.toggle(pid::trigDynVel, "Dynamic velocity");
    dynVel->setTooltip("Master switch: off = every pad uses its fixed velocity");
    ignoreSung = &f.toggle(pid::ignoreSung, "Ignore sung notes");
    ignoreSung->setTooltip("While you hold a sung note (and for 300 ms after), soft onsets such as sung syllables do "
                           "not fire pads. Clear, hard hits still fire. Never applies while training.");
    styleLabel(sungCount, "", juce::Justification::centredLeft);
    sungCount.setTooltip("Onsets ignored because you were singing (since the audio engine started)");
    addAndMakeVisible(sungCount);
    styleLabel(hint,
               "Click Train on a pad and make that sound until the pass is full (it stops by itself). "
               "Enable TRIGGERS in the header.",
               juce::Justification::centredLeft);
    hint.setMinimumHorizontalScale(1.0f);
    styleLabel(progress, "", juce::Justification::centredLeft);
    progress.setColour(juce::Label::textColourId, colours::accent2);
    progress.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    addAndMakeVisible(hint);
    addAndMakeVisible(progress);
    for (int s = 0; s < vox::kMaxTriggerSlots; ++s) {
        pads.push_back(std::make_unique<TriggerPad>(proc, s));
        addAndMakeVisible(*pads.back());
    }
    lastFireCount = proc.ui.fireCount.load();
}

void TriggersPanel::resized() {
    auto r = content();
    auto top = r.removeFromTop(78);
    for (auto* k : {minInterval, noteLength, minMatch, window}) k->setBounds(top.removeFromLeft(72));
    top.removeFromLeft(6);
    auto ppCol = top.removeFromLeft(100);
    perPass->setBounds(ppCol.removeFromTop(44).withTrimmedTop(4));
    top.removeFromLeft(10);
    auto velCol = top.removeFromLeft(140);
    dynVel->setBounds(velCol.removeFromTop(26));
    fixedVel->setBounds(velCol.removeFromTop(44));
    top.removeFromLeft(10);
    progress.setBounds(top.removeFromTop(22));
    auto sungRow = top.removeFromTop(24);
    ignoreSung->setBounds(sungRow.removeFromLeft(150));
    sungCount.setBounds(sungRow);
    hint.setBounds(top);

    r.removeFromTop(6);
    const int cols = 4, rows = 2;
    const int pw = r.getWidth() / cols, ph = juce::jmin(170, r.getHeight() / rows);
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
    fixedVel->slider.setEnabled(!paramOn(proc, pid::trigDynVel));
    const bool ign = paramOn(proc, pid::ignoreSung);
    sungCount.setText(ign ? "ignored: " + juce::String(proc.ui.sungSuppressed.load()) : juce::String("off"),
                      juce::dontSendNotification);
    const int ts = proc.ui.trainingSlot.load();
    if (ts >= 0)
        progress.setText("Training " + proc.getSlotName(ts) + ": " + juce::String(proc.ui.examplesThisPass.load()) + " / "
                             + juce::String(paramInt(proc, pid::trigPerPass)),
                         juce::dontSendNotification);
    else
        progress.setText(paramOn(proc, pid::triggersOn) ? juce::String() : juce::String("TRIGGERS are off (header)"),
                         juce::dontSendNotification);
}

//==============================================================================
// Dial column (one control dial)
DialColumn::DialColumn(VoxCueProcessor& p, int d, const juce::String& n, juce::Colour c)
    : proc(p), dial(d), f(p.apvts, *this), meter(c, true) {
    styleLabel(caption, n, juce::Justification::centredLeft);
    caption.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    caption.setColour(juce::Label::textColourId, c);
    addAndMakeVisible(caption);
    addAndMakeVisible(meter);
    on = &f.toggle(pid::dialOn(d), "On");
    cc = &f.number(pid::dialCC(d), "CC");
    cc->slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 36, 18);
    outMin = &f.hslider(pid::dialMin(d), "Out min");
    outMax = &f.hslider(pid::dialMax(d), "Out max");
    for (auto* s : {outMin, outMax}) {
        s->slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 30, 16);
        s->label.setJustificationType(juce::Justification::centredLeft);
    }
    map.setTooltip("Sends only this dial's CC for 1 s (sweep). Use it while FL's Link to controller / MIDI learn waits.");
    map.onClick = [this] {
        proc.requestDialLearn(dial);
        highlightTicks = 30;
    };
    addAndMakeVisible(map);
}

void DialColumn::paint(juce::Graphics& g) {
    g.setColour(colours::background.withAlpha(0.5f));
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2.0f), 6.0f);
}

void DialColumn::resized() {
    auto r = getLocalBounds().reduced(6);
    auto top = r.removeFromTop(22);
    caption.setBounds(top.removeFromLeft(top.getWidth() / 2));
    on->setBounds(top);
    map.setBounds(r.removeFromBottom(26));
    r.removeFromBottom(4);
    outMax->setBounds(r.removeFromBottom(36), 14);
    outMin->setBounds(r.removeFromBottom(36), 14);
    cc->setBounds(r.removeFromBottom(40), 14);
    r.removeFromBottom(4);
    meter.setBounds(r.withSizeKeepingCentre(juce::jmin(36, r.getWidth()), r.getHeight()));
}

void DialColumn::refresh(float value) {
    meter.setValue(value);
    const bool learning = proc.learningDial() == dial || highlightTicks > 0;
    if (highlightTicks > 0) --highlightTicks;
    map.setToggleState(learning, juce::dontSendNotification);
    map.setColour(juce::TextButton::buttonColourId, learning ? colours::accent.darker(0.3f) : colours::control);
    map.setButtonText(learning ? "MAPPING" : "MAP");
    const bool dialOn = paramOn(proc, pid::dialOn(dial));
    for (auto* s : {cc, outMin, outMax}) s->slider.setEnabled(dialOn);
}

//==============================================================================
// Expression panel
ExpressionPanel::ExpressionPanel(VoxCueProcessor& p) : Panel("Control dials to CC"), proc(p), f(p.apvts, *this) {
    const char* const names[vox::kNumDials] = {"ENV", "AAA", "EEE", "OOO"};
    const juce::Colour cols[vox::kNumDials] = {colours::accent, juce::Colour(0xffe86fff), juce::Colour(0xff7aa7ff),
                                               juce::Colour(0xffffd166)};
    for (int d = 0; d < vox::kNumDials; ++d) {
        dials[d] = std::make_unique<DialColumn>(proc, d, names[d], cols[d]);
        addAndMakeVisible(*dials[d]);
    }
    styleLabel(status, "", juce::Justification::centredLeft);
    addAndMakeVisible(status);
    attack = &f.knob(pid::envAttack, "Attack");
    release = &f.knob(pid::envRelease, "Release");
    floorDb = &f.knob(pid::exprFloor, "Floor");
    ceilDb = &f.knob(pid::exprCeil, "Ceiling");
    smoothing = &f.knob(pid::exprSmoothing, "Smoothing");
}

void ExpressionPanel::resized() {
    auto r = content();
    status.setBounds(r.removeFromTop(20));
    r.removeFromTop(4);
    auto knobs = r.removeFromRight(juce::jmin(190, r.getWidth() / 3));
    const int kh = juce::jmin(90, knobs.getHeight() / 3);
    auto k1 = knobs.removeFromTop(kh);
    attack->setBounds(k1.removeFromLeft(k1.getWidth() / 2).reduced(3));
    release->setBounds(k1.reduced(3));
    auto k2 = knobs.removeFromTop(kh);
    floorDb->setBounds(k2.removeFromLeft(k2.getWidth() / 2).reduced(3));
    ceilDb->setBounds(k2.reduced(3));
    smoothing->setBounds(knobs.removeFromTop(kh).withSizeKeepingCentre(knobs.getWidth() / 2, kh).reduced(3));
    r.removeFromRight(6);
    const int cw = r.getWidth() / vox::kNumDials;
    for (auto& d : dials) d->setBounds(r.removeFromLeft(cw).reduced(2, 0));
}

void ExpressionPanel::refresh() {
    const float v[vox::kNumDials] = {proc.ui.env.load(), proc.ui.vowelA.load(), proc.ui.vowelE.load(),
                                     proc.ui.vowelO.load()};
    for (int d = 0; d < vox::kNumDials; ++d) dials[d]->refresh(v[d]);
    const bool exprOn = paramOn(proc, pid::expressionOn);
    status.setText(!exprOn ? "Enable EXPRESSION in the header. MAP sends one dial's CC so FL can link it."
                           : (proc.ui.voiced.load() ? "voiced" : "silent / unvoiced"),
                   juce::dontSendNotification);
}

//==============================================================================
// Assign panel
AssignPanel::AssignPanel(VoxCueProcessor& p) : Panel("Assign"), proc(p), f(p.apvts, *this), expression(p) {
    styleLabel(midiCaption, "MIDI CHANNELS", juce::Justification::centredLeft);
    styleLabel(bendCaption, "PITCH BEND", juce::Justification::centredLeft);
    styleLabel(hint, "Set the instrument's bend range to the same value. Chord channel: Chords tab.",
               juce::Justification::topLeft);
    hint.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&midiCaption, &bendCaption, &hint}) addAndMakeVisible(*l);
    noteCh = &f.number(pid::noteChannel, "Notes (+ chords)");
    trigCh = &f.number(pid::trigChannel, "Triggers");
    exprCh = &f.number(pid::exprChannel, "Control dial CCs");
    bendMode = &f.combo(pid::bendMode, "Bend mode");
    bendMode->combo.changeItemText(2, "Exact (follows voice)");
    bendMode->combo.changeItemText(3, "Assisted (anchored)");
    bendMode->combo.setTooltip("Exact: bend follows your voice closely. Assisted: bend switches off near note centres "
                               "(anchor strength follows Stickiness), slides still bend.");
    bendTarget = &f.combo(pid::bendTarget, "Bend applies to");
    bendTarget->combo.setTooltip("Only matters when chords play on their own channel");
    bendRange = &f.number(pid::bendRange, "Bend range (semitones)");
    addAndMakeVisible(expression);
}

void AssignPanel::resized() {
    auto r = content();
    auto left = r.removeFromLeft(juce::jmin(210, r.getWidth() / 4));
    midiCaption.setBounds(left.removeFromTop(18));
    for (auto* c : {noteCh, trigCh, exprCh}) c->setBounds(left.removeFromTop(44).withTrimmedRight(30));
    left.removeFromTop(8);
    bendCaption.setBounds(left.removeFromTop(18));
    bendMode->setBounds(left.removeFromTop(44).withTrimmedRight(10));
    bendTarget->setBounds(left.removeFromTop(44).withTrimmedRight(10));
    bendRange->setBounds(left.removeFromTop(44).withTrimmedRight(30));
    hint.setBounds(left.removeFromTop(40).withTrimmedRight(10));
    r.removeFromLeft(8);
    expression.setBounds(r);
}

void AssignPanel::refresh() {
    const bool bendOn = paramInt(proc, pid::bendMode) > 0;
    bendRange->slider.setEnabled(bendOn);
    bendTarget->combo.setEnabled(bendOn && paramOn(proc, pid::chordsOn) && paramInt(proc, pid::chordChannel) != 0);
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
    styleLabel(stickyInfo, "", juce::Justification::centredLeft);
    for (auto* l : {&audioCaption, &pitchCaption, &trigCaption, &latency, &stickyInfo}) addAndMakeVisible(*l);

    monitor = &f.combo(pid::monitor, "Audio output");
    previewLevel = &f.hslider(pid::previewLevel, "Preview synth level");
    gain = &f.hslider(pid::inputGain, "Input gain");
    reportLatency = &f.toggle(pid::reportLatency, "Report latency to host");
    reportLatency->setTooltip("Off (recommended for live playing): the host does not delay-compensate VoxCue. "
                              "On: the host shifts the whole project by the analysis delay.");
    latComp = &f.toggle(pid::capLatencyComp, "Capture: compensate delay");
    latComp->setTooltip("Move captured takes earlier by the analysis delay so clips line up with the bar grid");
    for (auto* l : {previewLevel, gain}) l->label.setJustificationType(juce::Justification::centredLeft);

    noteGate = &f.knob(pid::noteGate, "Gate");
    minConf = &f.knob(pid::minConfidence, "Confidence");
    onset = &f.knob(pid::onsetMs, "Onset");
    onset->slider.setTooltip("Consistent pitch needed before a note starts from silence");
    minNote = &f.knob(pid::minNoteMs, "Min note");
    hyst = &f.knob(pid::hysteresis, "Hysteresis");
    hyst->slider.setTooltip("Extra distance the voice must move before the note changes");
    advanced = &f.toggle(pid::pitchAdvanced, "Advanced: set hysteresis / min note directly (ignores Stickiness)");
    scoop = &f.knob(pid::scoopBias, "Scoop wait");
    scoop->slider.setTooltip("Singers often slide up into a note. This upward bias (cents, fading over 40 ms) keeps "
                             "the note below from sounding first. 0 = off. Not used with the Instrument range.");
    glide = &f.toggle(pid::glideDetect, "Glide detect: change note as soon as a slide lands");
    glide->setTooltip("Commit a legato note change as soon as a smooth slide reaches the new note, instead of "
                      "waiting for the minimum note length");
    noteDynVel = &f.toggle(pid::noteDynVel, "Dynamic velocity");
    noteVel = &f.number(pid::noteFixedVel, "Fixed velocity");

    trigSens = &f.knob(pid::trigSensitivity, "Sensitivity");
    trigGate = &f.knob(pid::trigGate, "Gate");
}

void SettingsPanel::resized() {
    auto r = content();
    auto left = r.removeFromLeft(juce::jmin(250, r.getWidth() / 3));
    audioCaption.setBounds(left.removeFromTop(20));
    monitor->setBounds(left.removeFromTop(44).withTrimmedRight(20));
    left.removeFromTop(4);
    previewLevel->setBounds(left.removeFromTop(42).withTrimmedRight(10));
    gain->setBounds(left.removeFromTop(42).withTrimmedRight(10));
    left.removeFromTop(6);
    reportLatency->setBounds(left.removeFromTop(24));
    latComp->setBounds(left.removeFromTop(24));
    latency.setBounds(left.removeFromTop(juce::jmin(left.getHeight(), 72)).withTrimmedRight(10));

    r.removeFromLeft(14);
    pitchCaption.setBounds(r.removeFromTop(20));
    auto row = r.removeFromTop(92);
    const int kw = juce::jmin(84, (row.getWidth() - 150) / 6);
    for (auto* k : {noteGate, minConf, onset, minNote, hyst, scoop}) k->setBounds(row.removeFromLeft(kw).reduced(3));
    auto velCol = row.removeFromLeft(150).reduced(6, 4);
    noteDynVel->setBounds(velCol.removeFromTop(26));
    noteVel->setBounds(velCol.removeFromTop(44));
    advanced->setBounds(r.removeFromTop(24));
    glide->setBounds(r.removeFromTop(24));
    stickyInfo.setBounds(r.removeFromTop(20));

    r.removeFromTop(10);
    trigCaption.setBounds(r.removeFromTop(20));
    auto row2 = r.removeFromTop(92);
    for (auto* k : {trigSens, trigGate}) k->setBounds(row2.removeFromLeft(kw).reduced(3));
}

void SettingsPanel::refresh() {
    const int lat = proc.ui.latency.load();
    const int rep = proc.ui.reportedLatency.load();
    const double sr = proc.ui.sampleRate.load();
    latency.setText("Analysis delay: " + juce::String(lat) + " samples (" + juce::String(1000.0 * lat / sr, 1)
                        + " ms @ " + juce::String(sr / 1000.0, 1) + " kHz), voice range "
                        + vox::voiceRangeName(logic::voiceRangeFromParam(paramInt(proc, pid::voiceRange)))
                        + ".\nReported to host: "
                        + (rep > 0 ? juce::String(rep) + " samples" : juce::String("none (live mode)")) + ".",
                    juce::dontSendNotification);
    noteVel->slider.setEnabled(!paramOn(proc, pid::noteDynVel));
    previewLevel->slider.setEnabled(paramInt(proc, pid::monitor) == 2);
    const bool adv = paramOn(proc, pid::pitchAdvanced);
    hyst->slider.setEnabled(adv);
    minNote->slider.setEnabled(adv);
    scoop->slider.setEnabled(logic::voiceRangeFromParam(paramInt(proc, pid::voiceRange)) != vox::VoiceRange::Instrument);
    const float st = proc.param(pid::stickiness);
    stickyInfo.setText(adv ? juce::String("Hysteresis and Min note are used as set; Stickiness (Play tab) is ignored.")
                           : "Stickiness " + percent(st) + " (Play tab) sets hysteresis "
                                 + juce::String(juce::roundToInt(vox::stickinessToHysteresisCents(st))) + " ct, min note "
                                 + juce::String(juce::roundToInt(vox::stickinessToMinNoteMs(st))) + " ms.",
                       juce::dontSendNotification);
}

//==============================================================================
// Calibration overlay
CalibrationOverlay::CalibrationOverlay(VoxCueProcessor& p) : proc(p) {
    heading.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
    heading.setColour(juce::Label::textColourId, colours::text);
    for (auto* l : {&body, &values}) {
        l->setJustificationType(juce::Justification::topLeft);
        l->setColour(juce::Label::textColourId, colours::text);
        l->setFont(juce::Font(juce::FontOptions(13.0f)));
        l->setMinimumHorizontalScale(1.0f);
    }
    values.setColour(juce::Label::textColourId, colours::dim);
    for (auto* c : std::initializer_list<juce::Component*>{&heading, &body, &values, &progress, &level, &startBtn,
                                                            &applyBtn, &retryBtn, &cancelBtn})
        addAndMakeVisible(c);
    startBtn.onClick = [this] { show(Page::Running); };
    retryBtn.onClick = [this] { show(Page::Running); };
    applyBtn.onClick = [this] {
        proc.applyCalibration(result);
        close();
    };
    cancelBtn.onClick = [this] {
        if (page == Page::Running) proc.cancelCalibration();
        close();
    };
    setVisible(false);
}

void CalibrationOverlay::open() {
    setVisible(true);
    toFront(false);
    show(Page::Intro);
}

void CalibrationOverlay::close() { setVisible(false); }

juce::Rectangle<int> CalibrationOverlay::card() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(540, getWidth() - 40), juce::jmin(380, getHeight() - 40));
}

void CalibrationOverlay::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black.withAlpha(0.6f));
    const auto c = card().toFloat();
    g.setColour(colours::panel);
    g.fillRoundedRectangle(c, 10.0f);
    g.setColour(colours::accent.withAlpha(0.6f));
    g.drawRoundedRectangle(c, 10.0f, 1.5f);
}

void CalibrationOverlay::resized() {
    auto r = card().reduced(20, 16);
    heading.setBounds(r.removeFromTop(28));
    r.removeFromTop(6);
    auto buttons = r.removeFromBottom(30);
    const int bw = 90;
    cancelBtn.setBounds(buttons.removeFromRight(bw));
    buttons.removeFromRight(8);
    retryBtn.setBounds(buttons.removeFromRight(bw));
    buttons.removeFromRight(8);
    applyBtn.setBounds(buttons.removeFromRight(bw));
    startBtn.setBounds(applyBtn.getBounds());
    r.removeFromBottom(10);
    if (page == Page::Running) {
        level.setBounds(r.removeFromBottom(10));
        r.removeFromBottom(8);
        progress.setBounds(r.removeFromBottom(14));
        r.removeFromBottom(8);
    }
    if (page == Page::Result) {
        // Message on top, measured / suggested values right under it.
        body.setBounds(r.removeFromTop(juce::jmin(70, r.getHeight() / 3)));
        r.removeFromTop(6);
        values.setBounds(r);
    } else {
        body.setBounds(r);
    }
}

void CalibrationOverlay::show(Page p) {
    page = p;
    startBtn.setVisible(p == Page::Intro);
    applyBtn.setVisible(p == Page::Result);
    retryBtn.setVisible(p == Page::Result);
    progress.setVisible(p == Page::Running);
    level.setVisible(p == Page::Running);
    values.setVisible(p == Page::Result);
    if (p == Page::Intro) {
        heading.setText("Calibrate your microphone", juce::dontSendNotification);
        body.setText("Use the mic, distance and interface gain you will perform with.\n\n"
                         "Step 1 (2 s): stay quiet so VoxCue can measure the room noise.\n"
                         "Step 2 (4 s): sing a few notes and make a few soft and loud mouth sounds "
                         "(kick, snare, hat), at performance volume.\n\n"
                         "Afterwards VoxCue suggests an input gain, the pitch, trigger and control dial "
                         "thresholds, and a trigger sensitivity for your dynamic range. Re-run it when you "
                         "change mic or room.",
                     juce::dontSendNotification);
    } else if (p == Page::Running) {
        sawRunning = false;
        proc.startCalibration();
        heading.setText("Step 1 of 2: stay quiet", juce::dontSendNotification);
        body.setText("Measuring the noise floor...", juce::dontSendNotification);
        progress.setValue(0.0f);
    } else {
        result = proc.calibrationResult();
        heading.setText(result.ok ? "Calibration OK" : "Check your input", juce::dontSendNotification);
        const auto c = logic::calibrationParams(result);
        body.setText(juce::String(result.message)
                         + (result.ok ? (c.setTrigSensitivity
                                             ? "\nApply sets the input gain, the pitch and trigger gates, the trigger "
                                               "sensitivity and the control dial level range."
                                             : "\nApply sets the input gain, the pitch and trigger gates and the control "
                                               "dial level range. Too few separate sounds for a sensitivity "
                                               "suggestion: retry with soft and loud mouth sounds.")
                                      : juce::String()),
                     juce::dontSendNotification);
        heading.setColour(juce::Label::textColourId, result.ok ? colours::accent : colours::warn);
        auto db = [](float v) { return juce::String(v, 1) + " dB"; };
        const juce::String dyn = result.eventCount >= logic::kMinCalibrationEvents
                                     ? db(result.voiceDynamicRangeDb) + " over " + juce::String(result.eventCount)
                                           + " sounds"
                                     : "not measured (" + juce::String(result.eventCount) + " sounds)";
        values.setText("Noise floor " + db(result.noiseFloorDb) + "    Voice " + db(result.voiceP50Db) + " (loud "
                           + db(result.voiceP90Db) + ", peak " + db(result.voicePeakDb) + ")\n"
                           + "Voiced " + percent(result.voicedFraction) + "    Clipped samples "
                           + juce::String(result.clippedSamples) + "\nDynamic range " + dyn
                           + "\n\nSuggested: input gain " + (c.inputGainDb >= 0 ? "+" : "") + db(c.inputGainDb)
                           + ",  pitch gate " + db(c.noteGateDb) + ",\ntrigger gate " + db(c.trigGateDb)
                           + ",  trigger sensitivity "
                           + (c.setTrigSensitivity ? percent(c.trigSensitivity) : juce::String("unchanged"))
                           + ",\ndial level range " + db(c.exprFloorDb) + " .. " + db(c.exprCeilDb),
                       juce::dontSendNotification);
        applyBtn.setEnabled(result.ok);
        applyBtn.setTooltip(result.ok ? "Set input gain, gates, trigger sensitivity and level range"
                                      : "Fix the problem and retry");
    }
    if (p != Page::Result) heading.setColour(juce::Label::textColourId, colours::text);
    resized();
    repaint();
}

void CalibrationOverlay::refresh() {
    if (!isVisible() || page != Page::Running) return;
    const auto ph = proc.calibrationPhase();
    level.setValue(juce::jmap(juce::jlimit(-60.0f, 0.0f, proc.ui.levelDb.load()), -60.0f, 0.0f, 0.0f, 1.0f));
    if (ph == vox::CalPhase::NoiseFloor || ph == vox::CalPhase::Voice) {
        sawRunning = true;
        const bool voice = ph == vox::CalPhase::Voice;
        heading.setText(voice ? "Step 2 of 2: sing and make mouth sounds" : "Step 1 of 2: stay quiet",
                        juce::dontSendNotification);
        body.setText(voice ? "Sing a few notes, then make a few soft and a few loud mouth sounds (kick, snare, "
                             "hat) at the volume you perform with..."
                           : "Measuring the noise floor. Don't make a sound...",
                     juce::dontSendNotification);
        progress.setValue(proc.calibrationPhaseProgress());
    } else if (ph == vox::CalPhase::Done) {
        show(Page::Result);
    } else if (sawRunning) {   // Idle again: the host restarted audio
        show(Page::Intro);
        body.setText("Calibration was interrupted (audio restarted). Press Start to try again.",
                     juce::dontSendNotification);
    }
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
// Learn panel
LearnPanel::LearnPanel() : Panel("Learn") {
    for (int i = 0; i < learn::numGuides(); ++i) {
        auto b = std::make_unique<juce::TextButton>(juce::String::fromUTF8(learn::guide(i).title));
        b->setClickingTogglesState(false);
        b->setRadioGroupId(4711);
        b->onClick = [this, i] { select(i); };
        addAndMakeVisible(*b);
        items.push_back(std::move(b));
    }
    heading.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    heading.setColour(juce::Label::textColourId, colours::accent);
    addAndMakeVisible(heading);
    text.setMultiLine(true, true);
    text.setReadOnly(true);
    text.setCaretVisible(false);
    text.setScrollbarsShown(true);
    text.setFont(juce::Font(juce::FontOptions(14.0f)));
    text.setColour(juce::TextEditor::backgroundColourId, colours::background);
    text.setColour(juce::TextEditor::outlineColourId, colours::panelEdge);
    text.setColour(juce::TextEditor::focusedOutlineColourId, colours::panelEdge);
    text.setBorder(juce::BorderSize<int>(8, 10, 8, 10));
    addAndMakeVisible(text);
    select(0);
}

void LearnPanel::select(int index) {
    index = juce::jlimit(0, learn::numGuides() - 1, index);
    current = index;
    for (int i = 0; i < int(items.size()); ++i) {
        auto& b = *items[size_t(i)];
        b.setToggleState(i == index, juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId, i == index ? colours::accent.darker(0.6f) : colours::control);
        b.setColour(juce::TextButton::textColourOffId, i == index ? colours::text : colours::dim);
    }
    heading.setText(juce::String(index + 1) + ". " + juce::String::fromUTF8(learn::guide(index).title),
                    juce::dontSendNotification);
    text.setText(learn::bodyText(index), false);
    text.moveCaretToTop(false);
}

void LearnPanel::resized() {
    auto r = content();
    auto list = r.removeFromLeft(juce::jlimit(180, 260, r.getWidth() / 4));
    const int h = juce::jlimit(24, 34, list.getHeight() / juce::jmax(1, int(items.size())) - 4);
    for (auto& b : items) {
        b->setBounds(list.removeFromTop(h));
        list.removeFromTop(4);
    }
    r.removeFromLeft(10);
    heading.setBounds(r.removeFromTop(24));
    r.removeFromTop(4);
    text.setBounds(r);
}

//==============================================================================
// Editor
VoxCueEditor::VoxCueEditor(VoxCueProcessor& p)
    : AudioProcessorEditor(p), proc(p), f(p.apvts, *this), profileBar(p), calibration(p) {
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
    inputMeter.setTooltip("Input level - click to calibrate your mic");
    inputMeter.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    inputMeter.onClick = [this] { calibration.open(); };
    styleLabel(levelLabel, "", juce::Justification::centredLeft);
    levelLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(levelLabel);

    calibrate.setTooltip("Mic calibration: measures room noise and your voice, then suggests gain and thresholds");
    calibrate.onClick = [this] { calibration.open(); };
    addAndMakeVisible(calibrate);
    panic.setTooltip("Send All Notes Off on every VoxCue channel");
    panic.onClick = [this] { proc.requestPanic(); };
    addAndMakeVisible(panic);

    playPanel = new PlayPanel(proc);
    keyPanel = new KeyPanel(proc);
    triggersPanel = new TriggersPanel(proc);
    chordsPanel = new ChordsPanel(proc);
    assignPanel = new AssignPanel(proc);
    capturePanel = new CapturePanel(proc);
    settingsPanel = new SettingsPanel(proc);
    learnPanel = new LearnPanel();
    const auto tabBg = colours::background;
    tabs.addTab("Play", tabBg, playPanel, true);
    tabs.addTab("Key", tabBg, keyPanel, true);
    tabs.addTab("Train", tabBg, triggersPanel, true);
    tabs.addTab("Chords", tabBg, chordsPanel, true);
    tabs.addTab("Assign", tabBg, assignPanel, true);
    tabs.addTab("Capture", tabBg, capturePanel, true);
    tabs.addTab("Settings", tabBg, settingsPanel, true);
    tabs.addTab("Learn", tabBg, learnPanel, true);
    tabs.setTabBarDepth(30);
    tabs.setOutline(0);
    addAndMakeVisible(tabs);
    addChildComponent(calibration);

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
    calibration.setBounds(r);
    auto header = r.removeFromTop(52).reduced(10, 8);
    title.setBounds(header.removeFromLeft(88));
    const int bw = juce::jlimit(88, 96, header.getWidth() / 10);   // "EXPRESSION" must fit at 820 px
    for (auto* b : {pitchBtn, trigBtn, exprBtn}) b->setBounds(header.removeFromLeft(bw).reduced(3, 2));
    header.removeFromLeft(8);
    panic.setBounds(header.removeFromRight(58).reduced(2));
    calibrate.setBounds(header.removeFromRight(82).reduced(2));
    header.removeFromRight(6);
    const int profW = juce::jlimit(180, 380, header.getWidth() - 110);
    profileBar.setBounds(header.removeFromLeft(profW).withSizeKeepingCentre(profW, 32));
    header.removeFromLeft(10);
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
    calibration.refresh();

    // Refresh only what's visible.
    switch (tabs.getCurrentTabIndex()) {
        case 0: playPanel->refresh(); break;
        case 1: keyPanel->refresh(); break;
        case 2: triggersPanel->refresh(); break;
        case 3: chordsPanel->refresh(); break;
        case 4: assignPanel->refresh(); break;
        case 5: capturePanel->refresh(); break;
        case 6: settingsPanel->refresh(); break;
        default: break;
    }
}

} // namespace voxcue
