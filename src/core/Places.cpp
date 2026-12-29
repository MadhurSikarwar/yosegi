#include "Places.h"
#include "Media.h"
#include "System.h"

namespace yosegi
{
namespace
{
/** What names a file in a project, and where the way to it from the project is kept. */
struct Named { const char* path; const char* relative; };
constexpr Named all[] { { "originalPath", "relativePath" }, { "impulsePath", "impulseRelative" }, { "cover", "coverRelative" }, { "keptPath", "keptRelative" } };

/** Does something with every object in the project that names a file. */
void each (const var& v, const std::function<void (juce::DynamicObject&, const Named&)>& f, int depth = 0)
{
    if (depth > 24) return; // no project is as deep
    if (auto* a = v.getArray()) for (auto& x : *a) each (x, f, depth + 1);
    if (auto* o = v.getDynamicObject())
    {
        for (auto& n : all) if (o->hasProperty (n.path) && o->getProperty (n.path).toString().isNotEmpty()) f (*o, n);
        const auto inside = o->getProperties(); /* a copy, because properties may come */ for (auto& p : inside) if (p.value.isObject() || p.value.isArray()) each (p.value, f, depth + 1);
    }
}
bool fromWindows (const String& path) { return (path.length() > 2 && path[1] == ':' && (path[2] == '\\' || path[2] == '/')) || path.startsWith ("\\\\"); }
} // namespace

String nameInPath (const String& path)
{
    bool strokes = fromWindows (path); if constexpr (onWindows) strokes = true; // elsewhere the other stroke is a letter like any other
    return (strokes ? path.replaceCharacter ('\\', '/') : path).fromLastOccurrenceOf ("/", false, false);
}
juce::File mediaFolder (const juce::File& project) { return project.getSiblingFile (project.getFileNameWithoutExtension() + " media"); }

juce::File findNear (const juce::File& project, const String& path, const String& relative, const std::function<bool (const juce::File&)>& same)
{
    const auto top = project.getParentDirectory(); auto there = [&] (const juce::File& f) { return reachable (f.getFullPathName(), project).existsAsFile(); };
    // A way that begins anew somewhere else is no way from the project. Projects of Windows have it with the other stroke, which may be a part of a name elsewhere.
    if (relative.isNotEmpty() && ! juce::File::isAbsolutePath (relative) && ! fromWindows (relative))
    {
        if (const auto f = top.getChildFile (relative); there (f)) return f;
        if (const auto f = top.getChildFile (relative.replaceCharacter ('\\', '/')); there (f)) return f;
    }
    const auto name = nameInPath (path); if (name.isEmpty()) return {}; const juce::File folders[] { mediaFolder (project), top };
    for (auto& d : folders) if (const auto f = d.getChildFile (name); there (f)) return f;
    std::vector<juce::File> others; for (auto& d : folders) for (auto& f : d.findChildFiles (juce::File::findFiles, false)) { if (f.getFileName().equalsIgnoreCase (name)) return f; if (same && others.size() < 500 && f.getFileExtension().equalsIgnoreCase (name.fromLastOccurrenceOf (".", true, false))) others.push_back (f); }
    for (auto& f : others) if (same (f)) return f;
    return {};
}

void addRelativePaths (var& project, const juce::File& file)
{
    each (project, [&] (juce::DynamicObject& o, const Named& n)
    {
        const auto f = reachable (o.getProperty (n.path).toString(), file); if (! f.existsAsFile()) return;
        const auto r = f.getRelativePathFrom (file.getParentDirectory()); if (juce::File::isAbsolutePath (r) || fromWindows (r)) return; // it is on another drive
        o.setProperty (n.relative, onWindows ? r.replaceCharacter ('\\', '/') : r);
    });
}
void followPaths (var& project, const juce::File& file)
{
    each (project, [&] (juce::DynamicObject& o, const Named& n)
    {
        const auto path = o.getProperty (n.path).toString(); if (reachable (path, file).existsAsFile()) return;
        const auto hash = String (n.path) == "originalPath" ? o.getProperty ("hash").toString() : String(); std::function<bool (const juce::File&)> same; if (hash.isNotEmpty() && o.getProperty ("parentId").toString().isEmpty()) same = [&hash] (const juce::File& f) { try { return contentHash (f, {}) == hash; } catch (const std::exception&) { return false; } };
        if (const auto f = findNear (file, path, o.getProperty (n.relative).toString(), same); f != juce::File()) o.setProperty (n.path, f.getFullPathName());
    });
}
} // namespace yosegi
