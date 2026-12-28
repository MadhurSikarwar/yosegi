// Stands in for Python when the tests separate a song. It takes the same arguments and leaves the same files, and YOSEGI_FAKE says what goes wrong.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

int main (int argc, char** argv)
{
    auto env = [] (const char* n) { const char* v = std::getenv (n); return std::string (v ? v : ""); }; const auto how = env ("YOSEGI_FAKE"); for (int i = 1; i < argc; ++i) if (std::string (argv[i]) == "-c") { printf ("gpu=\n"); return 0; } /* whether everything is installed */ if (argc < 10) return 2;
    if (const auto log = env ("YOSEGI_FAKE_LOG"); ! log.empty()) std::ofstream (std::filesystem::path (log), std::ios::app) << argv[argc - 4] << "\n";
    const std::filesystem::path in = argv[argc - 7], out = argv[argc - 1]; const int channels = std::atoi (argv[argc - 6]); std::ifstream f (in, std::ios::binary); std::vector<char> raw ((std::istreambuf_iterator<char> (f)), {}); const auto* x = reinterpret_cast<const float*> (raw.data()); const size_t frames = raw.size() / 4 / (size_t) channels;
    printf ("@{\"device\": \"cpu\", \"weights\": \"fake\"}\n@{\"progress\": 0.5, \"message\": \"Separating on CPU\"}\n"); fflush (stdout); std::this_thread::sleep_for (std::chrono::milliseconds (how == "slow" ? 20000 : 150)); if (how == "crash") { std::ofstream (out / "drums.f32") << "half"; printf ("The model went wrong\n"); return 1; }
    float gain = 0.1f; for (auto* n : { "drums", "bass", "other", "vocals" }) { std::vector<float> y (frames * 2); for (size_t i = 0; i < y.size(); ++i) y[i] = gain * x[i / 2 * (size_t) channels + (channels > 1 ? i % 2 : 0)]; gain += 0.1f; if (how == "short") y.pop_back(); std::ofstream o (out / (std::string (n) + ".f32"), std::ios::binary); o.write (reinterpret_cast<const char*> (y.data()), (std::streamsize) (y.size() * 4)); }
    std::ofstream (out / "input.tmp") << "left over"; return 0;
}
