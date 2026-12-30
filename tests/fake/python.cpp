// Stands in for Python when the tests separate a song. It takes the same arguments and leaves the same files, and YOSEGI_FAKE says what goes wrong.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

int main (int argc, char** argv)
{
    auto env = [] (const char* n) { const char* v = std::getenv (n); return std::string (v ? v : ""); }; const auto how = env ("YOSEGI_FAKE"); for (int i = 1; i < argc; ++i) if (std::string (argv[i]) == "-c") { printf ("gpu=\n"); return 0; } /* whether everything is installed */
    if (argc > 2 && std::string (argv[argc - 2]) == "--get")
    {
        // A model comes in as many parts as YOSEGI_FAKE_MODEL names, "file:bytes" with spaces between them. The one that YOSEGI_FAKE says is "away <key>" cannot be had.
        if (how == "away " + std::string (argv[argc - 1])) { fprintf (stderr, "The model could not be downloaded (no route). Check the connection, then try again\n"); return 1; }
        std::vector<std::pair<std::string, long long>> parts; { const auto all = env ("YOSEGI_FAKE_MODEL"); for (size_t i = 0; i < all.size();) { const auto e = std::min (all.find (' ', i), all.size()), c = all.find (':', i); parts.emplace_back (all.substr (i, c - i), std::atoll (all.c_str() + c + 1)); i = e + 1; } } const auto to = std::filesystem::path (env ("YOSEGI_HOME")) / "models"; std::filesystem::create_directories (to);
        for (size_t k = 0; k < parts.size(); ++k)
        {
            const auto n = parts[k].second; for (int part = 0; part <= 2; ++part) { printf ("@{\"progress\": 0.02, \"message\": \"Downloading the model%s (%lld of %lld MB)\"}\n", parts.size() > 1 ? (", part " + std::to_string (k + 1) + " of " + std::to_string (parts.size())).c_str() : "", (n * part / 2) >> 20, n >> 20); fflush (stdout); }
            std::ofstream (to / parts[k].first).put (0); std::filesystem::resize_file (to / parts[k].first, (std::uintmax_t) n);
        }
        printf ("@{\"progress\": 1, \"message\": \"The model is here\"}\n"); return 0;
    }
    if (argc < 10) return 2;
    if (const auto log = env ("YOSEGI_FAKE_LOG"); ! log.empty()) std::ofstream (std::filesystem::path (log), std::ios::app) << argv[argc - 4] << "\n";
    const std::filesystem::path in = argv[argc - 7], out = argv[argc - 1]; const int channels = std::atoi (argv[argc - 6]); std::ifstream f (in, std::ios::binary); std::vector<char> raw ((std::istreambuf_iterator<char> (f)), {}); const auto* x = reinterpret_cast<const float*> (raw.data()); const size_t frames = raw.size() / 4 / (size_t) channels;
    printf ("@{\"device\": \"cpu\", \"weights\": \"fake\"}\n@{\"progress\": 0.5, \"message\": \"Separating on CPU\"}\n"); fflush (stdout); std::this_thread::sleep_for (std::chrono::milliseconds (how == "slow" ? 20000 : 150)); if (how == "crash") { std::ofstream (out / "drums.f32") << "half"; printf ("The model went wrong\n"); return 1; }
    float gain = 0.1f; for (auto* n : { "drums", "bass", "other", "vocals" }) { std::vector<float> y (frames * 2); for (size_t i = 0; i < y.size(); ++i) y[i] = gain * x[i / 2 * (size_t) channels + (channels > 1 ? i % 2 : 0)]; gain += 0.1f; if (how == "short") y.pop_back(); std::ofstream o (out / (std::string (n) + ".f32"), std::ios::binary); o.write (reinterpret_cast<const char*> (y.data()), (std::streamsize) (y.size() * 4)); }
    std::ofstream (out / "input.tmp") << "left over"; return 0;
}
