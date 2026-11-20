# VoxCue – voice-to-MIDI plugin (work in progress)

Independent, clean-room voice-to-MIDI instrument for FL Studio (VST3) and other DAWs.
Feature goals are benchmarked against public descriptions of Vochlea Dubler 2 (see `docs/`),
but no Vochlea code, models or assets are used.

- `core/` – pure C++17 DSP engine (no dependencies): pitch → notes/bends/chords, beatbox triggers, vowel/level → CC.
- `tests/` – unit tests with synthetic signals (`cmake -B build && cmake --build build && ctest --test-dir build`).
- `plugin/` – JUCE wrapper (VST3 + Standalone), `-DVOX_BUILD_PLUGIN=ON`.

## Building

Requirements: CMake ≥ 3.22, a C++17 compiler (MSVC 2022, Clang, GCC), Ninja or Visual Studio/Xcode.

```bash
# Core library + unit tests only (no dependencies)
cmake -S . -B build -DVOX_BUILD_TESTS=ON
cmake --build build && ctest --test-dir build --output-on-failure

# Plugin (VST3 + Standalone; + AU on macOS). JUCE 8.0.4 is fetched automatically (FetchContent)…
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVOX_BUILD_PLUGIN=ON -DVOX_BUILD_TESTS=OFF
cmake --build build
# …or use a local JUCE checkout instead of downloading it:
cmake -S . -B build -G Ninja -DVOX_BUILD_PLUGIN=ON -DVOX_JUCE_DIR=/path/to/JUCE -DVOX_BUILD_TESTS=OFF

# Windows / MSVC
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVOX_BUILD_PLUGIN=ON -DVOX_BUILD_TESTS=OFF
cmake --build build --config Release --target VoxCue_VST3
```

Outputs land in `build/plugin/VoxCue_artefacts/<Config>/` (`VST3/VoxCue.vst3`, `Standalone/VoxCue[.exe]`,
`AU/VoxCue.component`). Linux needs the usual JUCE packages:
`libasound2-dev libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev`.
CI (`.github/workflows/voxcue.yml` at the repo root) runs the tests and publishes the Windows VST3 as the
`VoxCue-VST3-Windows` artifact. FL Studio installation and routing: [`docs/fl-studio-setup.md`](docs/fl-studio-setup.md).

The plugin is built as an audio **effect with MIDI output** (load it on the mixer insert that carries your mic);
see the setup guide for why.

### Licensing note (JUCE)

The `core/` engine has no third-party dependencies, but the plugin links **JUCE 8**, which is dual-licensed:
**AGPLv3** or a **commercial JUCE licence** (Starter/Indie/Pro). Distributing VoxCue binaries under AGPLv3 means
publishing the complete corresponding source under AGPLv3; a **closed-source or commercial release requires an
appropriate JUCE licence** (check the current JUCE licence terms and revenue limits). VST3 is a trademark of
Steinberg Media Technologies GmbH; the VST3 SDK bundled with JUCE carries Steinberg's own licence terms
(check the version JUCE ships).

## Plugin features (beyond the core engine)

- **Capture tab** (`plugin/Source/MidiCapture.*`, `CaptureView.*`): built-in MIDI capture with a 20-take clip
  history, clean-up (ghost/passing notes, fragment merge, double-hit removal), optional 1/16 quantise, key
  suggestion and transpose-to-key, `.mid` export (type 1, 960 PPQ) by drag-and-drop or *Save*.
- **Profiles** (`plugin/Source/Profiles.*`): named full-state profiles in `<user app data>/VoxCue/Profiles/*.voxprofile`,
  with three factory profiles.
- **Preview synth** (`plugin/Source/PreviewSynth.*`): 8-voice audition synth with simple synthesised drums
  (*Settings → Audio output → Preview synth*).
- **Latency reporting** is off by default (*Settings → Report latency to host*), so FL Studio does not
  delay-compensate the whole project.

Headless tests for this plugin-side logic are built with the plugin (`VoxCuePluginTests`, option
`VOX_BUILD_PLUGIN_TESTS`, on by default):

```bash
cmake --build build --target VoxCuePluginTests
./build/plugin/VoxCuePluginTests_artefacts/Release/VoxCuePluginTests
```
