#pragma once
#include <juce_core/juce_core.h>

namespace yosegi::test
{
/** The real Demucs needs a model from the network, and nobody has agreed to a download by running the tests. So they use it only with models that this computer has already, which go into the folder of the test, or when YOSEGI_TEST_DOWNLOADS is 1. Everything around it is tried with a program that stands in for it.
    `files` are the first letters of the files that will be asked for. */
inline bool modelsAreHere (const juce::File& homeOfTest, const juce::StringArray& files)
{
    if (juce::SystemStats::getEnvironmentVariable ("YOSEGI_TEST_DOWNLOADS", {}) == "1") return true;
    const auto have = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".yosegi/models"), to = homeOfTest.getChildFile ("models"); to.createDirectory();
    for (auto& name : files)
    {
        const auto found = have.findChildFiles (juce::File::findFiles, false, name + "*.safetensors"); if (found.isEmpty()) return false;
        for (auto& f : found) if (const auto copy = to.getChildFile (f.getFileName()); ! copy.existsAsFile() && ! f.copyFileTo (copy)) return false;
    }
    return true;
}
} // namespace yosegi::test
