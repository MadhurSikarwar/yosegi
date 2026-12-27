#pragma once
#include "Watched.h"
#include "core/Dsp.h"
#include <chrono>
#include <iostream>

/** Minimal test registry: TEST ("name") { CHECK (...); } */
namespace yosegi::test
{
struct Case { const char* name; void (*run)(); };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int failures = 0;
struct Add { Add (const char* n, void (*f)()) { cases().push_back ({ n, f }); } };

inline void check (bool ok, const char* expr, const char* file, int line, const std::string& info = {})
{
    if (ok) return;
    ++failures; std::cout << "    FAILED " << juce::File (file).getFileName() << ":" << line << "  " << expr << (info.empty() ? "" : "  [" + info + "]") << std::endl;
}
inline int runAll (const juce::String& filter)
{
    // "2/4" runs the second of four equal parts, so that parts can run side by side. Anything else picks tests by name.
    int run = 0, bad = 0, at = 0; const int parts = filter.containsOnly ("0123456789/") ? filter.fromFirstOccurrenceOf ("/", false, false).getIntValue() : 0, part = filter.getIntValue();
    for (auto& c : cases())
    {
        if (const juce::String n (c.name); (n.startsWith ("stress") || n.startsWith ("bench")) && ! filter.startsWithIgnoreCase (n.upToFirstOccurrenceOf (":", false, false))) continue; // takes long, so it has to be asked for
        if (parts > 0 && juce::String (c.name).startsWith ("speed")) continue; // measures time, so nothing may run beside it: "speed" runs these alone
        if (parts > 0 ? at++ % parts != part - 1 : ! juce::String (c.name).containsIgnoreCase (filter)) continue;
        const int before = failures; const auto t = std::chrono::steady_clock::now(); ++run;
        try { c.run(); } catch (const std::exception& e) { ++failures; std::cout << "    threw: " << e.what() << std::endl; }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now() - t).count();
        bad += failures > before; std::cout << (failures > before ? "FAIL " : "ok   ") << c.name << "  (" << ms << " ms)" << std::endl;
    }
    std::cout << run - bad << " passed, " << bad << " failed" << std::endl;
    return bad ? 1 : 0;
}
} // namespace yosegi::test

#define SG_CAT2(a, b) a##b
#define SG_CAT(a, b) SG_CAT2 (a, b)
#define TEST(name) static void SG_CAT (test_, __LINE__)(); static yosegi::test::Add SG_CAT (add_, __LINE__) (name, SG_CAT (test_, __LINE__)); static void SG_CAT (test_, __LINE__)()
#define CHECK(x) yosegi::test::check ((x), #x, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, tol) do { const double va = (a), vb = (b); yosegi::test::check (std::abs (va - vb) <= (tol), #a " ~ " #b, __FILE__, __LINE__, std::to_string (va) + " vs " + std::to_string (vb)); } while (0)
