#include "CaptureView.h"

#include <algorithm>
#include <cmath>

namespace voxcue {

namespace {
void style(juce::Label& l, const juce::String& text, juce::Justification j = juce::Justification::centredLeft) {
    l.setText(text, juce::dontSendNotification);
    l.setJustificationType(j);
    l.setColour(juce::Label::textColourId, colours::dim);
    l.setFont(juce::Font(juce::FontOptions(12.0f)));
    l.setMinimumHorizontalScale(0.7f);
}

juce::String seconds(double s) { return juce::String(s, s < 10.0 ? 1 : 0) + " s"; }

juce::String signedSemis(int st) { return (st > 0 ? "+" : "") + juce::String(st) + " st"; }
} // namespace

//==============================================================================
// Preview
void TakePreview::setTake(const capture::Take* take) {
    hasTake = take != nullptr;
    if (hasTake) {
        rendered = capture::renderTake(*take);
        percussion = take->percussionChannels;
    } else {
        rendered = {};
    }
    repaint();
}

void TakePreview::paint(juce::Graphics& g) {
    auto area = getLocalBounds().toFloat();
    g.setColour(colours::background);
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(colours::panelEdge);
    g.drawRoundedRectangle(area.reduced(0.5f), 6.0f, 1.0f);
    area = area.reduced(6.0f);

    if (!hasTake || rendered.notes.empty()) {
        g.setColour(colours::dim);
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawFittedText(hasTake ? "This take has no notes in the current view."
                                 : "Sing or beatbox: every phrase becomes a take here.\n"
                                   "Drag a take's grip into FL Studio's Playlist or Piano roll.",
                         area.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    auto isPerc = [this](const capture::Note& n) { return ((percussion >> ((n.channel - 1) & 15)) & 1u) != 0; };
    int lo = 127, hi = 0;
    std::vector<int> drums;
    for (const auto& n : rendered.notes) {
        if (isPerc(n)) {
            if (std::find(drums.begin(), drums.end(), n.note) == drums.end()) drums.push_back(n.note);
        } else {
            lo = std::min(lo, n.note);
            hi = std::max(hi, n.note);
        }
    }
    std::sort(drums.begin(), drums.end());
    const bool hasMel = lo <= hi;
    if (hasMel && hi - lo < 12) {
        const int pad = (12 - (hi - lo)) / 2;
        lo -= pad;
        hi = lo + 12;
    }
    auto drumArea = area;
    auto melArea = area;
    if (!drums.empty() && hasMel) drumArea = melArea.removeFromBottom(area.getHeight() * 0.3f);

    const double len = std::max(0.25, rendered.lengthSec);
    auto xOf = [&](double t) { return area.getX() + float(t / len) * area.getWidth(); };

    // beat / bar grid
    const double beat = 60.0 / rendered.bpm;
    int b = 0;
    for (double t = 0.0; t <= len + 1e-9; t += beat, ++b) {
        g.setColour(b % 4 == 0 ? colours::panelEdge.brighter(0.3f) : colours::panelEdge);
        g.fillRect(xOf(t), area.getY(), 1.0f, area.getHeight());
    }
    if (!drums.empty() && hasMel) {
        g.setColour(colours::panelEdge);
        g.fillRect(area.getX(), drumArea.getY() - 1.0f, area.getWidth(), 1.0f);
    }

    const float melRow = hasMel ? melArea.getHeight() / float(hi - lo + 1) : 0.0f;
    const float drumRow = drums.empty() ? 0.0f : drumArea.getHeight() / float(drums.size());
    for (const auto& n : rendered.notes) {
        juce::Rectangle<float> r;
        const float x0 = xOf(n.start), x1 = std::max(xOf(n.end), x0 + 2.0f);
        if (isPerc(n)) {
            const auto idx = size_t(std::find(drums.begin(), drums.end(), n.note) - drums.begin());
            const float y = drumArea.getBottom() - float(idx + 1) * drumRow;
            r = {x0, y + 1.0f, std::max(4.0f, x1 - x0), std::max(2.0f, drumRow - 2.0f)};
            g.setColour(colours::accent2.withAlpha(0.45f + 0.55f * float(n.velocity) / 127.0f));
        } else {
            const float y = melArea.getBottom() - float(n.note - lo + 1) * melRow;
            r = {x0, y + 0.5f, x1 - x0, std::max(2.0f, melRow - 1.0f)};
            g.setColour(colours::accent.withAlpha(0.45f + 0.55f * float(n.velocity) / 127.0f));
        }
        g.fillRoundedRectangle(r, 2.0f);
    }
    if (hasMel) {
        g.setColour(colours::dim);
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText(midiNoteName(hi), melArea.removeFromTop(12.0f), juce::Justification::topLeft);
        g.drawText(midiNoteName(lo), melArea.removeFromBottom(12.0f), juce::Justification::bottomLeft);
    }
}

//==============================================================================
// Row
TakeRow::TakeRow(CapturePanel& o) : owner(o) {
    addAndMakeVisible(handle);
    handle.setTooltip("Drag into FL Studio (Playlist, Piano roll or Channel rack)");
    style(info, "");
    info.setColour(juce::Label::textColourId, colours::text);
    info.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(info);

    cleanBtn.setTooltip("Clean: ghost and passing notes removed, fragments merged. Raw: exactly what was played");
    quantBtn.setTooltip("Quantise notes to 1/16 at the take's tempo");
    keyBtn.setTooltip("Transpose the take from its suggested key to the key selected on the Play tab");
    saveBtn.setTooltip("Save as a .mid file");
    delBtn.setTooltip("Delete this take");
    cleanBtn.onClick = [this] { owner.toggleClean(id); };
    quantBtn.onClick = [this] { owner.toggleQuantise(id); };
    keyBtn.onClick = [this] { owner.toggleTranspose(id); };
    saveBtn.onClick = [this] { owner.saveTake(id); };
    delBtn.onClick = [this] { owner.deleteTake(id); };
    for (auto* b : {&cleanBtn, &quantBtn, &keyBtn, &saveBtn, &delBtn}) addAndMakeVisible(*b);
}

void TakeRow::update(const capture::Take& t, bool sel) {
    id = t.id;
    isSelected = sel;
    juce::String s;
    s << "#" << t.id << "   " << t.started.formatted("%H:%M:%S") << "   " << seconds(t.lengthSec) << "   "
      << t.noteCount() << " notes";
    if (t.key.valid()) s << "   " << t.key.shortName();
    info.setText(s, juce::dontSendNotification);
    cleanBtn.setButtonText(t.useCleaned ? "Clean" : "Raw");
    cleanBtn.setToggleState(t.useCleaned, juce::dontSendNotification);
    quantBtn.setToggleState(t.quantise, juce::dontSendNotification);
    keyBtn.setButtonText(t.transpose == 0 ? juce::String("To key") : signedSemis(t.transpose));
    keyBtn.setToggleState(t.transpose != 0, juce::dontSendNotification);
    keyBtn.setEnabled(t.key.valid());
    repaint();
}

void TakeRow::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(1.0f, 2.0f);
    g.setColour(isSelected ? colours::control.brighter(0.08f) : colours::panel);
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(isSelected ? colours::accent : colours::panelEdge);
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
}

void TakeRow::resized() {
    auto r = getLocalBounds().reduced(4, 5);
    handle.setBounds(r.removeFromLeft(30));
    r.removeFromLeft(6);
    delBtn.setBounds(r.removeFromRight(26));
    r.removeFromRight(3);
    saveBtn.setBounds(r.removeFromRight(44));
    r.removeFromRight(3);
    keyBtn.setBounds(r.removeFromRight(54));
    r.removeFromRight(3);
    quantBtn.setBounds(r.removeFromRight(40));
    r.removeFromRight(3);
    cleanBtn.setBounds(r.removeFromRight(50));
    r.removeFromRight(4);
    info.setBounds(r);
}

void TakeRow::mouseDown(const juce::MouseEvent&) { owner.select(id); }

void TakeRow::DragHandle::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(isMouseOver() ? colours::accent.withAlpha(0.35f) : colours::control);
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(colours::accent);
    const float cx = r.getCentreX(), cy = r.getCentreY();
    for (int i = -1; i <= 1; ++i) g.fillRect(cx - 7.0f, cy + float(i) * 4.0f - 0.75f, 14.0f, 1.5f);
}

void TakeRow::DragHandle::mouseDown(const juce::MouseEvent&) {
    dragging = false;
    row.owner.select(row.id);
}

void TakeRow::DragHandle::mouseDrag(const juce::MouseEvent& e) {
    if (dragging || e.getDistanceFromDragStart() < 4) return;
    dragging = true;
    row.owner.dragTake(row.id, this);
}

//==============================================================================
// Panel
CapturePanel::CapturePanel(VoxCueProcessor& p) : Panel("Capture"), proc(p), f(p.apvts, *this) {
    arm = &f.modeButton(pid::captureArm, "ARMED");
    arm->setTooltip("While armed, every phrase VoxCue plays is kept as a take (it stays armed between takes)");
    mode = &f.combo(pid::captureMode, "Record");
    gap = &f.number(pid::takeGap, "Take gap (s)");
    minNote = &f.number(pid::capMinNote, "Clean: min note (ms)");
    clearAll.setTooltip("Delete every take in the clip history");
    clearAll.onClick = [this] {
        cap().clear();
        selected = -1;
    };
    addAndMakeVisible(clearAll);

    style(recState, "");
    recState.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    style(details, "");
    style(status, "Drag the grip of a take into FL Studio's Playlist or Piano roll. Clips land in your temp folder.");
    details.setMinimumHorizontalScale(1.0f);
    status.setMinimumHorizontalScale(1.0f);
    for (auto* l : {&recState, &details, &status}) addAndMakeVisible(*l);

    list.setRowHeight(36);
    list.setColour(juce::ListBox::backgroundColourId, colours::background);
    list.setColour(juce::ListBox::outlineColourId, colours::panelEdge);
    list.setOutlineThickness(1);
    addAndMakeVisible(list);
    addAndMakeVisible(preview);
    lastSaveDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
}

CapturePanel::~CapturePanel() { list.setModel(nullptr); }

void CapturePanel::resized() {
    auto r = content();
    auto bar = r.removeFromTop(46);
    arm->setBounds(bar.removeFromLeft(96).withTrimmedTop(16).reduced(2, 0));
    bar.removeFromLeft(8);
    mode->setBounds(bar.removeFromLeft(110));
    bar.removeFromLeft(8);
    gap->setBounds(bar.removeFromLeft(110));
    bar.removeFromLeft(8);
    minNote->setBounds(bar.removeFromLeft(130));
    clearAll.setBounds(bar.removeFromRight(80).withTrimmedTop(16).reduced(2, 0));
    bar.removeFromRight(8);
    recState.setBounds(bar.withTrimmedTop(16));

    r.removeFromTop(8);
    status.setBounds(r.removeFromBottom(18));
    r.removeFromBottom(4);
    auto right = r.removeFromRight(juce::jmax(260, r.getWidth() * 2 / 5));
    list.setBounds(r.withTrimmedRight(8));
    details.setBounds(right.removeFromBottom(36));
    right.removeFromBottom(4);
    preview.setBounds(right);
}

void CapturePanel::setStatus(const juce::String& s) {
    status.setText(s, juce::dontSendNotification);
    status.setColour(juce::Label::textColourId, colours::text);
    statusTicks = 30 * 6;
}

void CapturePanel::refresh() {
    auto& c = cap();
    const auto& s = c.getSettings();
    juce::String st;
    const double bpm = proc.ui.hostBpm.load();
    if (!s.armed) {
        st = "Not armed";
        recState.setColour(juce::Label::textColourId, colours::dim);
    } else if (c.isRecording()) {
        st << "REC  take  " << seconds(c.liveLengthSec(proc.captureClock())) << "  " << c.liveNoteCount() << " notes";
        recState.setColour(juce::Label::textColourId, colours::warn);
    } else {
        st = "Armed - waiting for notes";
        recState.setColour(juce::Label::textColourId, colours::accent);
    }
    if (bpm > 0.0) st << "   |  host " << juce::String(bpm, 1) << " bpm" << (proc.ui.hostPlaying.load() ? ", playing" : "");
    recState.setText(st, juce::dontSendNotification);
    arm->setButtonText(s.armed ? "ARMED" : "ARM");

    if (statusTicks > 0 && --statusTicks == 0) {
        status.setText("Drag the grip of a take into FL Studio's Playlist or Piano roll.", juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, colours::dim);
    }

    if (c.changeCount() == lastChange) return;
    lastChange = c.changeCount();
    const auto& takes = c.takes();
    if (!takes.empty() && takes.front().id > newestSeen) {   // a new take: select it
        newestSeen = takes.front().id;
        selected = newestSeen;
    }
    if (c.findTake(selected) == nullptr) selected = takes.empty() ? -1 : takes.front().id;
    list.updateContent();
    list.repaint();
    updateDetails();
}

void CapturePanel::updateDetails() {
    const auto* t = cap().findTake(selected);
    preview.setTake(t);
    if (t == nullptr) {
        details.setText(cap().takes().empty() ? juce::String("No takes yet.") : juce::String(),
                        juce::dontSendNotification);
        return;
    }
    juce::String d;
    d << "Take " << t->id << ": " << seconds(t->lengthSec) << ", " << int(t->cleaned.size()) << " clean / "
      << int(t->raw.size()) << " raw notes, " << juce::String(t->bpm, 1) << " bpm" << (t->bpmFromHost ? " (host)" : " (default)")
      << "\n";
    if (t->key.valid())
        d << "Suggested key " << t->key.name() << " (fit " << juce::String(t->key.score, 2) << "), played in "
          << capture::keyName(t->keyRootAtCapture, t->keyMinorAtCapture);
    else
        d << "Triggers only (no key)";
    if (t->transpose != 0) d << ", transposed " << signedSemis(t->transpose);
    details.setText(d, juce::dontSendNotification);
}

int CapturePanel::getNumRows() { return int(cap().takes().size()); }

void CapturePanel::paintListBoxItem(int, juce::Graphics&, int, int, bool) {}

juce::Component* CapturePanel::refreshComponentForRow(int row, bool, juce::Component* existing) {
    const auto& takes = cap().takes();
    if (row < 0 || row >= int(takes.size())) {
        delete existing;
        return nullptr;
    }
    auto* r = dynamic_cast<TakeRow*>(existing);
    if (r == nullptr) {
        delete existing;
        r = new TakeRow(*this);
    }
    const auto& t = takes[size_t(row)];
    r->update(t, t.id == selected);
    return r;
}

void CapturePanel::select(int takeId) {
    if (selected == takeId) return;
    selected = takeId;
    cap().touch();
}

void CapturePanel::toggleClean(int takeId) {
    if (auto* t = cap().findTake(takeId)) {
        t->useCleaned = !t->useCleaned;
        selected = takeId;
        cap().touch();
    }
}

void CapturePanel::toggleQuantise(int takeId) {
    if (auto* t = cap().findTake(takeId)) {
        t->quantise = !t->quantise;
        selected = takeId;
        cap().touch();
    }
}

void CapturePanel::toggleTranspose(int takeId) {
    auto* t = cap().findTake(takeId);
    if (t == nullptr) return;
    selected = takeId;
    if (t->transpose != 0) {
        t->transpose = 0;
    } else {
        const int target = cap().getSettings().userRoot;
        t->transpose = capture::transposeToRoot(t->key, target);
        if (t->transpose == 0) setStatus("Take " + juce::String(takeId) + " is already in " + keyNames()[target] + ".");
        else setStatus("Take " + juce::String(takeId) + ": " + t->key.name() + " -> " + keyNames()[target] + " ("
                       + signedSemis(t->transpose) + ", drums unchanged)");
    }
    cap().touch();
}

void CapturePanel::saveTake(int takeId) {
    const auto* t = cap().findTake(takeId);
    if (t == nullptr) return;
    chooser = std::make_unique<juce::FileChooser>("Save take as MIDI file",
                                                  lastSaveDir.getChildFile(capture::suggestedFileName(*t)), "*.mid");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, takeId](const juce::FileChooser& fc) {
                             auto file = fc.getResult();
                             if (file == juce::File()) return;
                             file = file.withFileExtension("mid");
                             const auto* take = cap().findTake(takeId);
                             if (take == nullptr) return setStatus("That take was deleted.");
                             if (capture::writeMidiFile(*take, file)) {
                                 lastSaveDir = file.getParentDirectory();
                                 setStatus("Saved " + file.getFullPathName());
                             } else {
                                 setStatus("Could not write " + file.getFullPathName());
                             }
                         });
}

void CapturePanel::deleteTake(int takeId) {
    cap().removeTake(takeId);
    if (selected == takeId) selected = -1;
}

void CapturePanel::dragTake(int takeId, juce::Component* source) {
    const auto* t = cap().findTake(takeId);
    if (t == nullptr) return;
    const auto file = capture::MidiCapture::exportToTemp(*t);
    if (!file.existsAsFile()) return setStatus("Could not write the MIDI file to the temp folder.");
    setStatus("Dragging " + file.getFileName());
    juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, source);
}

} // namespace voxcue
