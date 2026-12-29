#include "Helpers.h"
#include "core/Spectral.h"
#include "core/System.h"

using namespace yosegi;
using namespace yosegi::test;
using juce::File;

/** One mix that uses nearly everything, made on every system and compared with the one that Windows made. tests/data/reference.f32 has every 37th sample of that. YOSEGI_WRITE_REFERENCE=1 writes it anew, which is only right when the sound was meant to change. */
namespace
{
constexpr int64 LENGTH = SR * 12; constexpr int STEP = 37;
/** Strokes of a tabla: a click, nearly harmonic tones, and a bass that glides. Quiet ones in between. */
float tabla (int64 i, int c)
{
    const double t = (double) (i % (SR / 5)) / SR; const auto k = i / (SR / 5); const double f = 294, loud = k % 4 == 1 ? 0.2 : 1, click = (double) ((i * 1103515245 + 12345) >> 8 & 0xffff) / 32768 - 1;
    double x = 0.5 * loud * std::exp (-t * 1400) * click; for (auto [h, a, s] : { std::array { 1.0, 0.5, 9.0 }, { 2.01, 0.9, 12.0 }, { 3.0, 0.5, 16.0 }, { 4.02, 0.3, 22.0 } }) x += 0.25 * loud * a * std::exp (-t * s) * std::sin (2 * pi * f * h * t);
    const double b = (double) (i % (SR * 2 / 5)) / SR; x += 0.4 * std::exp (-b * 4.5) * std::min (1.0, b * 300) * std::sin (2 * pi * (60 * b + 100 * std::min (b, 0.25) * std::min (b, 0.25))); return (float) (x * (c ? 0.6 : 0.8));
}
float voice (int64 i, int c) { const double t = (double) i / SR, f = 220 + 3 * std::sin (2 * pi * 5.3 * t); double x = 0; for (int h = 1; h < 14; ++h) x += std::sin (2 * pi * f * h * t) * std::exp (-std::pow ((f * h - 900) / 600, 2)); return (float) (0.1 * x * (std::sin (2 * pi * 0.23 * t) > -0.3) * (c ? 1.0 : 0.9)); }
float bass (int64 i, int) { const double t = (double) i / SR; return (float) (0.3 * std::sin (2 * pi * 55 * t) + 0.1 * std::sin (2 * pi * 110 * t)); }
float air (int64 i, int c) { const double t = (double) i / SR; return (float) (0.05 * std::sin (2 * pi * (9000 + 40 * t * t * (c + 1)) * t)); }

Project mix()
{
    Project p; p.sampleRate = SR; auto put = [&] (const char* name, const Source& s, std::vector<Effect> fx) { auto t = trackOf (s); t.name = name; t.effects = std::move (fx); t.clips[0].fadeIn = SR / 10; t.clips[0].fadeOut = SR / 2; p.add (std::move (t)); return p.tracks.size() - 1; };
    auto band = [] (BandType t, double f, double g, double q) { auto b = makeBand (t, f, g, q); return b; };
    const auto strokes = makeSource (LENGTH, 2, tabla), sung = makeSource (LENGTH, 2, voice);
    put ("tabla", strokes, { makeEffect (FxType::eq, {}, { band (BandType::bell, 300, 4, 1.2), band (BandType::highPass, 40, 0, 0.7), band (BandType::highShelf, 8000, -3, 0.7) }), makeEffect (FxType::compressor, { { "threshold", -24 }, { "ratio", 3 } }), makeEffect (FxType::transient) });
    // Slower, higher and with a hole in its spectrum.
    Recipe r; r.speed = 0.9; r.semitones = 2; r.edits = { { "e", SR * 2, SR * 3, 400, 2000, -24, 2048, {}, false } }; const auto made = renderRecipe (sung, SR, r, {}).first; put ("voice", made, { makeEffect (FxType::deesser), makeEffect (FxType::reverb) });
    put ("bass", makeSource (LENGTH, 2, bass), { makeEffect (FxType::saturation), makeEffect (FxType::limiter) });
    // Half the speed and one octave lower, by changing the rate alone.
    Recipe tape; tape.speed = 0.5; tape.keepPitch = false; put ("air", renderRecipe (makeSource (LENGTH / 2, 2, air), SR, tape, {}).first, { makeEffect (FxType::delay), makeEffect (FxType::chorus) });
    for (size_t i = 0; i < p.tracks.size(); ++i) { auto* t = p.edit (p.tracks[i]->id); t->pan = (double) i * 0.2 - 0.3; t->volume = { { 0, 0 }, { SR * (4 + (int64) i), -6 }, { SR * 10, 1.5 } }; t->panning = { { 0, 0 }, { SR * 6, 0.3 } }; }
    p.edit ("master")->effects = { makeEffect (FxType::multiband), makeEffect (FxType::limiter, { { "ceiling", -1 } }) }; return p;
}
File data (const char* name) { return File (String::fromUTF8 (YOSEGI_TEST_DATA)).getChildFile (name); }
}

TEST ("reference: one mix sounds the same on every system")
{
    const auto a = bounce (mix(), 0, LENGTH); std::vector<float> few; for (size_t i = 0; i < a.x.size(); i += STEP) few.push_back (a.x[i]); CHECK (a.frames() == LENGTH);
    const auto f = data ("reference.f32"); if (juce::SystemStats::getEnvironmentVariable ("YOSEGI_WRITE_REFERENCE", {}).isNotEmpty()) { f.getParentDirectory().createDirectory(); f.replaceWithData (few.data(), few.size() * 4); }
    juce::MemoryBlock b; CHECK (f.loadFileAsData (b) && b.getSize() == few.size() * 4); if (b.getSize() != few.size() * 4) return; const auto* was = static_cast<const float*> (b.getData());
    double worst = 0, sum = 0, all = 0; size_t where = 0, equal = 0; for (size_t i = 0; i < few.size(); ++i) { const double d = std::abs ((double) few[i] - was[i]); if (d > worst) { worst = d; where = i; } equal += few[i] == was[i]; sum += d * d; all += (double) was[i] * was[i]; }
    const double apart = sum > 0 ? 10 * std::log10 (sum / all) : -999; const String said = "loudest difference " + String (gainToDb (worst), 1) + " dB at " + String ((double) (where * STEP / 2) / SR, 2) + " s, all of it " + String (apart, 1) + " dB below the mix, " + String (100.0 * (double) equal / (double) few.size(), 1) + " % equal to the last bit; " + String (a.report.integrated, 2) + " LUFS";
    std::cout << "     " << systemName << ": " << said << std::endl;
    // Compilers may join a multiplication with the sum after it, which rounds once instead of twice, and each system has its own sine. That is the size of the last of 24 bits, and what loops makes of it. 16 bits end at -96 dB, and nobody hears -90 below a mix.
    CHECK (worst < dbToGain (-90)); CHECK (apart < -100);
}
