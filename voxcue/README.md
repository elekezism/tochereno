# VoxCue – voice-to-MIDI plugin (work in progress)

Independent, clean-room voice-to-MIDI instrument for FL Studio (VST3) and other DAWs.
Feature goals are benchmarked against public descriptions of Vochlea Dubler 2 (see `docs/`),
but no Vochlea code, models or assets are used.

- `core/` – pure C++17 DSP engine (no dependencies): pitch → notes/bends/chords, beatbox triggers, vowel/level → CC.
- `tests/` – unit tests with synthetic signals (`cmake -B build && cmake --build build && ctest --test-dir build`).
- `plugin/` – JUCE wrapper (VST3 + Standalone), `-DVOX_BUILD_PLUGIN=ON`.
