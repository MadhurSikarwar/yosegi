#include "Helpers.h"
#include "core/System.h"
#include <juce_events/juce_events.h>

/** A part of a test that has to be a program of its own. In processes.cpp. */
int child (const juce::StringArray&);
/** A program in the cage that tries what it can. In cage.cpp. */
int prisoner (int argc, char** argv);

int main (int argc, char** argv)
{
    if (argc > 1 && std::strcmp (argv[1], "child:prisoner") == 0) return prisoner (argc, argv); 
   #if defined (YOSEGI_ENGINE_ONLY)
    struct Messages { Messages() { juce::MessageManager::getInstance(); } ~Messages() { juce::MessageManager::deleteInstance(); } } init;
   #else
    juce::ScopedJuceInitialiser_GUI init;
   #endif
    if (argc > 1 && juce::String (argv[1]).startsWith ("child:")) { if (juce::String (argv[1]) == "child:lose") { static_cast<volatile char*> (std::memset (new char[1000], 1, 1000))[0]; return 0; } /* to see whether a check for lost memory finds any */ juce::StringArray a; for (int i = 1; i < argc; ++i) a.add (juce::String::fromUTF8 (argv[i])); return child (a); }
    // Tests keep their cache to themselves.
    yosegi::test::setEnv ("YOSEGI_HOME", yosegi::test::tempDir().getChildFile ("home").getFullPathName().toRawUTF8());
    yosegi::test::setEnv ("YOSEGI_CAGE", ("Yosegi.Tests." + juce::String (yosegi::test::ownName())).toRawUTF8()); const int failed = yosegi::test::runAll (argc > 1 ? argv[1] : ""); yosegi::Cage::remove(); return failed;
}
