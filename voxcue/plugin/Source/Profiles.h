#pragma once

// Named profiles (spec F03): full plugin state (parameters + trained triggers) stored as XML files in
// <userApplicationDataDirectory>/VoxCue/Profiles/<name>.voxprofile. Message thread only.
// Only depends on juce_core so it can be unit tested headless.

#include <functional>
#include <memory>
#include <vector>
#include <juce_core/juce_core.h>

namespace voxcue {

class ProfileManager {
public:
    static constexpr const char* kExtension = ".voxprofile";
    static constexpr const char* kRootTag = "VoxCueProfile";

    explicit ProfileManager(juce::File directory = defaultDirectory());
    static juce::File defaultDirectory();
    const juce::File& directory() const { return dir; }

    juce::StringArray list() const;                     // profile names, case-insensitive sorted
    bool exists(const juce::String& name) const;
    juce::File fileFor(const juce::String& name) const;
    static juce::String sanitise(const juce::String& name);   // legal, trimmed, max 64 chars
    juce::String uniqueName(const juce::String& base) const;  // "Name", "Name 2", "Name 3"...

    // `state` is the plugin state XML (whatever the processor produces); it is wrapped in a
    // <VoxCueProfile name=".." version="1"> element on disk.
    bool save(const juce::String& name, const juce::XmlElement& state, juce::String* error = nullptr);
    std::unique_ptr<juce::XmlElement> load(const juce::String& name, juce::String* error = nullptr) const;
    bool remove(const juce::String& name);
    bool rename(const juce::String& from, const juce::String& to, juce::String* error = nullptr);

    // Factory profiles are written once per directory (a marker file remembers the newest factory set
    // installed, so users can delete them and they stay deleted). A factory profile added in a later release
    // carries a higher `version`: it is installed once on directories whose marker is older (unless a profile
    // with that name exists). force = rewrite them all even if present.
    struct Factory {
        juce::String name;
        std::unique_ptr<juce::XmlElement> state;
        int version = 1;   // factory set that introduced it (1 = round 3, 2 = round 5)
    };
    int installFactoryProfiles(const std::function<std::vector<Factory>()>& make, bool force = false);

private:
    juce::File dir;
};

} // namespace voxcue
