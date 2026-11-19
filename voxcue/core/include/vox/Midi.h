#pragma once
#include <cstdint>
#include <vector>

namespace vox {

// One MIDI message, timestamped relative to the start of the current audio block.
struct MidiEvent {
    int sampleOffset = 0;
    uint8_t status = 0;   // e.g. 0x90 | (channel-1)
    uint8_t data1 = 0;
    uint8_t data2 = 0;

    static MidiEvent noteOn(int off, int ch, int note, int vel)  { return {off, uint8_t(0x90 | ((ch - 1) & 15)), uint8_t(note & 127), uint8_t(vel & 127)}; }
    static MidiEvent noteOff(int off, int ch, int note)          { return {off, uint8_t(0x80 | ((ch - 1) & 15)), uint8_t(note & 127), 0}; }
    static MidiEvent cc(int off, int ch, int ctl, int val)       { return {off, uint8_t(0xB0 | ((ch - 1) & 15)), uint8_t(ctl & 127), uint8_t(val & 127)}; }
    // bend14: 0..16383, centre 8192
    static MidiEvent pitchBend(int off, int ch, int bend14)      { return {off, uint8_t(0xE0 | ((ch - 1) & 15)), uint8_t(bend14 & 127), uint8_t((bend14 >> 7) & 127)}; }
};

using MidiOut = std::vector<MidiEvent>;

} // namespace vox
