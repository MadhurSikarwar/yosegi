#include "Helpers.h"
#include "core/System.h"

/** A part of a test that has to be a program of its own. In processes.cpp. */
int child (const juce::StringArray&);
/** A program in the cage that tries what it can. In cage.cpp. */
int prisoner (int argc, char** argv);

int main (int argc, char** argv)
{
    if (argc > 1 && std::strcmp (argv[1], "child:prisoner") == 0) return prisoner (argc, argv); juce::ScopedJuceInitialiser_GUI init; if (argc > 1 && juce::String (argv[1]).startsWith ("child:")) { juce::StringArray a; for (int i = 1; i < argc; ++i) a.add (juce::String::fromUTF8 (argv[i])); return child (a); }
    // Tests keep their cache to themselves.
    _putenv_s ("YOSEGI_HOME", yosegi::test::tempDir().getChildFile ("home").getFullPathName().toRawUTF8());
    _putenv_s ("YOSEGI_CAGE", ("Yosegi.Tests." + juce::String (yosegi::test::ownName())).toRawUTF8()); const int failed = yosegi::test::runAll (argc > 1 ? argv[1] : ""); yosegi::Cage::remove(); return failed;
}
