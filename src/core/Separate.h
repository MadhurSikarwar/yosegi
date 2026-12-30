#pragma once
#include "Media.h"

namespace yosegi
{
/** One file of a model, and how large it is. helper/separate.py knows where it comes from and its checksum. */
struct ModelFile { const char* name; int64 size; };
/** A network that takes songs apart. helper/separate.py has the same list, and its tests compare both. */
struct SeparationModel
{
    const char* key; const char* label; const char* note; std::vector<const char*> stems; std::vector<ModelFile> files;
    int memory; /* what it needs on a graphics card, in MB. With less it works in shorter pieces, or on the processor */ const char* network; /* its kind */ const char* maker; const char* licence; /* of the model itself */ const char* hands; /* the stem that hand drums such as a tabla mostly go into */ double pace; /* how many times the length of a song it takes on a processor with four cores, as measured */
    int64 size() const { int64 n = 0; for (auto& f : files) n += f.size; return n; }
};
const std::vector<SeparationModel>& separationModels();
/** The model with this key, or nullptr. */
const SeparationModel* separationModel (const String& key);
/** What somebody may want, and the model that does it best of those that were measured. docs/SEPARATION-BENCHMARKS.md has the numbers. */
struct SeparationPreset { const char* label; const char* note; const char* model; };
const std::vector<SeparationPreset>& separationPresets();
/** What people read about the size of a model. */
String megabytes (int64 bytes);
/** Where the models are, and whether all files of one are there. Whether they are whole is looked at each time before they are used. */
juce::File modelsFolder(); bool modelIsHere (const SeparationModel&);
/** Downloads a model now instead of when it is needed first. Goes on where an earlier try was broken off. The installer names the helper of the version that it has just put there, because its own folder has none. */
void getModel (const SeparationModel&, const Job&, const juce::File& helper = {});
/** Deletes a model from this computer. What was separated with it stays. Throws when one is being used. */
void removeModel (const SeparationModel&);

/** Whether songs can be separated here, and on what. Slow the first time, so call it from a job. */
struct SeparationSupport { bool ready = false; String gpu, problem, torch; int memory = 0; /* of the graphics card, in MB, or 0 when it does not say */ bool old = false; /* the setup would install a newer version */ };
SeparationSupport separationSupport();
/** A file or folder that comes with the program: beside it, or on macOS where an app keeps such things. */
juce::File besideProgram (const String& name);
/** The command that sets up FFmpeg or what separates songs, or puts newer versions in their place. */
juce::StringArray setupCommand (bool separation, bool renew);
/** A script that comes with the program. */
juce::File helperFile (const String& name);

enum class Device { automatic, gpu, cpu };
struct Stem { String name; Source source; };
struct Separation { std::vector<Stem> stems; String device; bool cached = false; };
/** The Python that separation runs in: the one that YOSEGI_PYTHON names, else the one in YOSEGI_HOME, else the one in the user's folder. */
juce::File separationPython();
/** True when the stem that a project names was made from this recording, by the model it says. It then counts as used. */
bool stemFits (const Media& stem, const Media& parent, int rate, const Job& = {});
/** Runs a neural network in a background program. Results are kept, so repeating a song is instant. */
Separation separate (const Source&, int rate, const String& model, Device, int passes, const Job&);
} // namespace yosegi
