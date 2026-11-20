#pragma once

// In-app Learn guides (F50): short step-by-step text guides shown on the Learn tab. Plain text only (no
// videos, images or links to fetch), written for this plugin. juce_core only, so the headless tests can check them.

#include <juce_core/juce_core.h>

namespace voxcue::learn {

struct Guide {
    const char* title;   // short, fits the guide list
    const char* body;    // UTF-8 text; paragraphs separated by blank lines, steps as "1. ..."
};

int numGuides();
const Guide& guide(int index);   // index is clamped
juce::String bodyText(int index);   // body as a juce::String (UTF-8 decoded)

} // namespace voxcue::learn
