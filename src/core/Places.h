#pragma once
#include "Model.h"

/** Projects that go from one computer to another, also to one with another system. A project names its files by where they were. Beside that it says where they lie seen from the project, and in the end what counts is what is in them. */
namespace yosegi
{
/** The name of the file in a path, whichever system the path is from. */
String nameInPath (const String& path);
/** Finds a file that is not where a project says: first where `relative` leads from the project, then beside the project and in its media folder. Letters may be large or small, because some systems do not tell them apart. A name that is written differently in other ways, with accents for example, counts only if `same` says that the file is the right one. Returns no file when there is none. */
juce::File findNear (const juce::File& project, const String& path, const String& relative, const std::function<bool (const juce::File&)>& same = {});
/** The folder that recordings are copied into when a project collects them. */
juce::File mediaFolder (const juce::File& project);
/** Adds to a project that is about to be saved where its files lie, seen from it. */
void addRelativePaths (var& project, const juce::File& file);
/** Puts right where the files of a project are, for this computer. What is not found keeps the path that it had, so that it is found again where it came from. */
void followPaths (var& project, const juce::File& file);
} // namespace yosegi
