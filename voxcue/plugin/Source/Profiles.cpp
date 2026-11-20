#include "Profiles.h"

namespace voxcue {

namespace {
constexpr const char* kFactoryMarker = ".factory-profiles-v1";

void setError(juce::String* e, const juce::String& msg) {
    if (e != nullptr) *e = msg;
}
} // namespace

ProfileManager::ProfileManager(juce::File directory) : dir(std::move(directory)) {}

juce::File ProfileManager::defaultDirectory() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("VoxCue")
        .getChildFile("Profiles");
}

juce::String ProfileManager::sanitise(const juce::String& name) {
    auto s = juce::File::createLegalFileName(name.trim()).trim();
    while (s.startsWithChar('.')) s = s.substring(1).trim();   // no hidden files
    return s.substring(0, 64).trim();
}

juce::File ProfileManager::fileFor(const juce::String& name) const {
    return dir.getChildFile(sanitise(name) + kExtension);
}

bool ProfileManager::exists(const juce::String& name) const {
    return sanitise(name).isNotEmpty() && fileFor(name).existsAsFile();
}

juce::StringArray ProfileManager::list() const {
    juce::StringArray names;
    if (!dir.isDirectory()) return names;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, juce::String("*") + kExtension))
        names.add(f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

juce::String ProfileManager::uniqueName(const juce::String& base) const {
    auto b = sanitise(base);
    if (b.isEmpty()) b = "Profile";
    if (!exists(b)) return b;
    for (int i = 2; i < 1000; ++i) {
        const auto candidate = b + " " + juce::String(i);
        if (!exists(candidate)) return candidate;
    }
    return b + " " + juce::Uuid().toString().substring(0, 6);
}

bool ProfileManager::save(const juce::String& name, const juce::XmlElement& state, juce::String* error) {
    const auto clean = sanitise(name);
    if (clean.isEmpty()) {
        setError(error, "Please enter a profile name.");
        return false;
    }
    if (!dir.createDirectory()) {
        setError(error, "Cannot create " + dir.getFullPathName());
        return false;
    }
    juce::XmlElement root(kRootTag);
    root.setAttribute("name", clean);
    root.setAttribute("version", 1);
    root.addChildElement(new juce::XmlElement(state));
    const auto file = fileFor(clean);
    if (!root.writeTo(file)) {
        setError(error, "Cannot write " + file.getFullPathName());
        return false;
    }
    return true;
}

std::unique_ptr<juce::XmlElement> ProfileManager::load(const juce::String& name, juce::String* error) const {
    const auto file = fileFor(name);
    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName(kRootTag) || xml->getFirstChildElement() == nullptr) {
        setError(error, "Not a valid VoxCue profile: " + file.getFullPathName());
        return nullptr;
    }
    return std::make_unique<juce::XmlElement>(*xml->getFirstChildElement());
}

bool ProfileManager::remove(const juce::String& name) {
    const auto f = fileFor(name);
    return f.existsAsFile() && f.deleteFile();
}

bool ProfileManager::rename(const juce::String& from, const juce::String& to, juce::String* error) {
    const auto clean = sanitise(to);
    if (clean.isEmpty()) {
        setError(error, "Please enter a profile name.");
        return false;
    }
    if (clean == sanitise(from)) return true;
    if (exists(clean)) {
        setError(error, "A profile called \"" + clean + "\" already exists.");
        return false;
    }
    auto state = load(from, error);
    if (state == nullptr) return false;
    if (!save(clean, *state, error)) return false;
    remove(from);
    return true;
}

int ProfileManager::installFactoryProfiles(const std::function<std::vector<Factory>()>& make, bool force) {
    const auto marker = dir.getChildFile(kFactoryMarker);
    // Marker contents: "...\nversion=N". The round-3 marker had no version line: it means set 1.
    int installed = 0;
    if (marker.existsAsFile()) {
        installed = 1;
        for (const auto& line : juce::StringArray::fromLines(marker.loadFileAsString()))
            if (line.trim().startsWith("version=")) installed = juce::jmax(1, line.trim().substring(8).getIntValue());
    }
    int written = 0, newest = installed;
    for (auto& f : make()) {
        newest = juce::jmax(newest, f.version);
        if (f.state == nullptr) continue;
        if (!force && (f.version <= installed || exists(f.name))) continue;
        if (save(f.name, *f.state)) ++written;
    }
    if (dir.isDirectory() && (force || newest != installed || !marker.existsAsFile()))
        marker.replaceWithText("VoxCue factory profiles installed. Delete this file to reinstall them.\nversion="
                               + juce::String(newest) + "\n");
    return written;
}

} // namespace voxcue
