#include "Helpers.h"
#include "core/Convert.h"
#include "core/Encode.h"
#include "core/System.h"
#if JUCE_WINDOWS
 #include <windows.h>
#endif

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** The way of a recording from its file into Yosegi and out again, with the files that phones, cameras and other programs make. */
namespace
{
void that (bool ok, const String& what, const String& info, int line) { yosegi::test::check (ok, what.toRawUTF8(), __FILE__, line, info.toStdString()); }
File folder() { static const auto d = [] { const auto f = tempDir().getChildFile ("pipeline"); f.createDirectory(); return f; }(); return d; }
void ff (juce::StringArray a) { a.insert (0, toolPath ("ffmpeg")); for (auto* x : { "-y", "error", "-v" }) a.insert (1, x); runTool (a, {}); }
String whyNot (const std::function<void()>& f) { try { f(); return {}; } catch (const std::exception& e) { return String::fromUTF8 (e.what()); } }
/** A tone that begins at a certain second, so that a file says by itself how its sound lies in time. */
File beep (const char* name, double at, double length, int rate = 48000, int channels = 2) { const auto f = folder().getChildFile (name); ff ({ "-f", "lavfi", "-i", "sine=f=1000:r=" + String (rate) + ":d=" + String (length - at), "-af", "adelay=" + String (juce::roundToInt (at * 1000)) + ":all=1,volume=8", "-ac", String (channels), f.getFullPathName() }); return f; }
/** The first moment that is louder than a hundredth, in seconds. */
double beginsAt (const Source& s, int rate) { const auto f = PcmFile::open (s); if (! f) return -1; for (int64 i = 0; i < s.frames * s.channels; ++i) if (std::abs (f->data()[i]) > 0.01f) return (double) (i / s.channels) / rate; return -1; }
}

TEST ("pipeline: videos whose pictures come at no steady rate, and two sounds in one file")
{
    const auto sound = beep ("tone.wav", 1.5, 4), second = beep ("other.wav", 0.2, 4), d = folder();
    // Pictures as a phone makes them in the dark: some quickly, some after a pause.
    const auto phone = d.getChildFile ("phone.mp4"); ff ({ "-f", "lavfi", "-i", "testsrc=s=160x120:r=30:d=4", "-i", sound.getFullPathName(), "-vf", "select='not(mod(n,7))+lt(mod(n,31),9)'", "-fps_mode", "vfr", "-c:v", "libx264", "-c:a", "aac", phone.getFullPathName() }); { const auto m = importMedia (phone, SR, {}); const double at = beginsAt (m.source, SR); that (m.kind == Media::Kind::video && std::abs ((double) m.source.frames / SR - 4) < 0.05 && std::abs (at - 1.5) < 0.03, "the sound keeps its time", String ((double) m.source.frames / SR, 3) + " s, the tone at " + String (at, 3), __LINE__); }
    // Two sounds: the first one is taken, as players do, and that is the same each time.
    const auto two = d.getChildFile ("two.mkv"); ff ({ "-i", sound.getFullPathName(), "-i", second.getFullPathName(), "-map", "0", "-map", "1", "-c:a", "flac", two.getFullPathName() }); const auto m = importMedia (two, SR, {}); const double at = beginsAt (m.source, SR); that (std::abs (at - 1.5) < 0.01, "the first of two", String (at, 3), __LINE__); const auto out = extractOriginal (two, d, {}); that (probe (out).info.codec == "flac" && std::abs (beginsAt (importMedia (out, SR, {}).source, SR) - 1.5) < 0.01, "and the same one is taken out", out.getFileName(), __LINE__);
}
TEST ("pipeline: rates and channels of every kind")
{
    for (int rate : { 8000, 11025, 22050, 32000, 37800, 44100, 88200, 96000, 176400, 192000 }) for (int channels : { 1, 2 })
    {
        const auto f = beep (("r" + String (rate) + "c" + String (channels) + ".wav").toRawUTF8(), 0.5, 2, rate, channels); const auto m = importMedia (f, SR, {}); const double at = beginsAt (m.source, SR); that (m.source.channels == channels && std::abs ((double) m.source.frames - SR * 2.0) <= 2 && std::abs (at - 0.5) < 0.002, "as long, and in its place", String (rate) + " Hz, " + String (channels) + ": " + String (m.source.frames) + ", " + String (at, 4), __LINE__);
        ExportSettings e; e.format = "flac"; e.sampleRate = rate <= 96000 && rate >= 44100 ? rate : 48000; e.channels = channels; const auto back = encode (m.source, SR, e, folder().getChildFile ("back.flac"), {}, true); that (std::abs (back.info.duration - 2) < 0.001 && back.info.channels == channels && back.info.sampleRate == e.sampleRate, "and out again", String (rate) + ": " + String (back.info.duration, 4) + " s, " + String (back.info.channels) + " channels", __LINE__);
    }
}
TEST ("pipeline: sound that begins later than the picture, or has a hole")
{
    // What happens to such files is written down here, so that it does not change unnoticed. Yosegi takes the sound as it is, one piece after the other: a player would wait in between.
    const auto tone = beep ("tone2.wav", 0, 4), d = folder(), late = d.getChildFile ("late.mkv"); ff ({ "-f", "lavfi", "-i", "testsrc=s=160x120:r=10:d=5", "-itsoffset", "0.7", "-i", tone.getFullPathName(), "-map", "0", "-map", "1", "-c:v", "libx264", "-c:a", "pcm_s16le", late.getFullPathName() });
    const auto m = importMedia (late, SR, {}); const double at = beginsAt (m.source, SR); printf ("     sound that begins 0.7 s after the picture: %.3f s long, begins at %.3f s\n", (double) m.source.frames / SR, at); that (std::abs ((double) m.source.frames / SR - 4) < 0.05 && at < 0.05, "it begins with its first sample", String (at, 3), __LINE__);
    const auto torn = d.getChildFile ("torn.mkv"); ff ({ "-i", tone.getFullPathName(), "-af", "aselect='not(between(t,1,2))'", "-c:a", "pcm_s16le", torn.getFullPathName() }); const double left = (double) importMedia (torn, SR, {}).source.frames / SR; printf ("     sound of 4 s with a hole of 1 s: %.3f s long\n", left); that (std::abs (left - 3) < 0.05, "what comes after a hole follows at once", String (left, 3), __LINE__);
}
TEST ("pipeline: names in every script, and folders that are very deep")
{
    const auto tone = beep ("t.wav", 0, 1); juce::StringArray names; for (auto* n : { "\xe0\xa4\xa4\xe0\xa4\xac\xe0\xa4\xb2\xe0\xa4\xbe \xe0\xa4\x95\xe0\xa4\xbe\xe0\xa4\xaf\xe0\xa4\xa6\xe0\xa4\xbe", "\xe5\xaf\x84\xe6\x9c\xa8\xe7\xb4\xb0\xe5\xb7\xa5", "\xd8\xb7\xd8\xa8\xd9\x84\xd8\xa9", "na\xc3\xafve \xf0\x9f\xa5\x81", "100% & (a) ^b, c; d=e 'f' [g]" }) names.add (String::fromUTF8 (n));
    for (auto& n : names) { const auto f = folder().getChildFile (n + ".wav"); tone.copyFileTo (f); const auto w = whyNot ([&] { importMedia (f, SR, {}); ExportSettings e; e.format = "mp3"; encode (makeSource (SR, 2, [] (int64 i, int) { return 0.2f * (float) std::sin (0.05 * (double) i); }), SR, e, f.withFileExtension ("mp3"), {}, true); }); that (w.isEmpty() && f.withFileExtension ("mp3").existsAsFile(), "a name", n + ": " + w, __LINE__); }
   #if JUCE_WINDOWS // elsewhere a path has thousands of letters
    // Longer than the 260 letters that programs for Windows used to have. The folder is made in a way that knows no such limit.
    auto deep = folder().getFullPathName(); CreateDirectoryW ((L"\\\\?\\" + std::wstring (deep.toWideCharPointer())).c_str(), nullptr); while (deep.length() < 300) { deep << "\\a folder with a rather long name"; CreateDirectoryW ((L"\\\\?\\" + std::wstring (deep.toWideCharPointer())).c_str(), nullptr); } const auto path = deep + "\\tone.wav"; const bool there = CopyFileW (tone.getFullPathName().toWideCharPointer(), (L"\\\\?\\" + std::wstring (path.toWideCharPointer())).c_str(), FALSE) != 0; CHECK (there);
    const File f (path); const auto w = whyNot ([&] { importMedia (f, SR, {}); }); ExportSettings e; const auto x = whyNot ([&] { encode (makeSource (SR, 2, [] (int64, int) { return 0.1f; }), SR, e, f.getSiblingFile ("out.wav"), {}, true); }); const auto s = writeSafely (f.getSiblingFile ("song.yosegi"), "{}", f.getSiblingFile ("song.yosegi.bak"), 1); printf ("     %d letters: reading %s; exporting %s; saving %s\n", path.length(), w.isEmpty() ? "works" : w.toRawUTF8(), x.isEmpty() ? "works" : x.toRawUTF8(), s.ok ? "works" : s.problem.toRawUTF8());
    that ((w.isEmpty() || w.contains ("too deep")) && (x.isEmpty() || x.length() > 20) && (s.ok || s.problem.length() > 10), "it works, or it is said why not", w + " | " + x + " | " + s.problem, __LINE__);
    auto away = deep; while (away.length() > folder().getFullPathName().length()) { const auto wide = L"\\\\?\\" + std::wstring (away.toWideCharPointer()); WIN32_FIND_DATAW q; auto* h = FindFirstFileW ((wide + L"\\*").c_str(), &q); if (h != INVALID_HANDLE_VALUE) { do if (! (q.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW ((wide + L"\\" + q.cFileName).c_str()); while (FindNextFileW (h, &q)); FindClose (h); } RemoveDirectoryW (wide.c_str()); away = away.upToLastOccurrenceOf ("\\", false, false); }
   #endif
}
