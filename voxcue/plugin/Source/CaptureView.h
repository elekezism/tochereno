#pragma once

// "Capture" tab: MIDI capture with clip history (F07-F11). Takes are listed newest first; each row has a
// drag handle (drag the .mid into FL Studio's playlist / piano roll / channel rack), Clean/Raw, 1/16
// quantise, transpose-to-key, Save and Delete. The selected take is drawn as a small piano roll.

#include <memory>
#include "PluginEditor.h"

namespace voxcue {

class CapturePanel;

// Mini piano roll of one rendered take.
class TakePreview final : public juce::Component {
public:
    void setTake(const capture::Take* take);
    void paint(juce::Graphics&) override;
private:
    capture::RenderedTake rendered;
    uint16_t percussion = 0;
    bool hasTake = false;
};

class TakeRow final : public juce::Component {
public:
    explicit TakeRow(CapturePanel& owner);
    void update(const capture::Take& take, bool selected);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    int takeId() const { return id; }

    // Grip that starts an external file drag of the exported take.
    class DragHandle final : public juce::Component, public juce::SettableTooltipClient {
    public:
        explicit DragHandle(TakeRow& r) : row(r) { setMouseCursor(juce::MouseCursor::DraggingHandCursor); }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override { dragging = false; }
    private:
        TakeRow& row;
        bool dragging = false;
    };

private:
    friend class DragHandle;
    CapturePanel& owner;
    int id = 0;
    bool isSelected = false;
    DragHandle handle{*this};
    juce::Label info;
    juce::TextButton cleanBtn, quantBtn{"1/16"}, keyBtn, saveBtn{"Save"}, delBtn{"X"};
};

class CapturePanel final : public Panel, private juce::ListBoxModel {
public:
    explicit CapturePanel(VoxCueProcessor&);
    ~CapturePanel() override;
    void resized() override;
    void refresh();

    // actions used by TakeRow
    void select(int takeId);
    void toggleClean(int takeId);
    void toggleQuantise(int takeId);
    void toggleTranspose(int takeId);
    void saveTake(int takeId);
    void deleteTake(int takeId);
    void dragTake(int takeId, juce::Component* source);
    int selectedId() const { return selected; }
    capture::MidiCapture& cap() { return proc.getCapture(); }

private:
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selectedRow) override;
    juce::Component* refreshComponentForRow(int row, bool selectedRow, juce::Component* existing) override;
    void updateDetails();
    void setStatus(const juce::String& s);

    VoxCueProcessor& proc;
    ControlFactory f;
    juce::TextButton* arm;
    ControlFactory::LabeledCombo* mode;
    ControlFactory::Labeled *gap, *minNote;
    juce::TextButton clearAll{"Clear all"};
    juce::Label recState, details, status;
    juce::ListBox list{"takes", this};
    TakePreview preview;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastSaveDir;
    int selected = -1;
    int lastChange = -1;
    int newestSeen = 0;
    int statusTicks = 0;
};

} // namespace voxcue
