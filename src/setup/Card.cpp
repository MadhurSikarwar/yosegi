// Which graphics card this computer has. Only one of NVIDIA can separate songs, and how much memory it has decides which model suits it.
#include <windows.h>
#include <dxgi.h>
#include <algorithm>
#pragma comment(lib, "dxgi.lib")

/** The memory of the largest card of NVIDIA, in MB, or 0 when there is none. Windows says it without a driver of NVIDIA being asked. */
int nvidiaMemory()
{
    IDXGIFactory1* all = nullptr; if (FAILED (CreateDXGIFactory1 (__uuidof (IDXGIFactory1), reinterpret_cast<void**> (&all)))) return 0; int most = 0; IDXGIAdapter1* card = nullptr;
    for (UINT i = 0; all->EnumAdapters1 (i, &card) == S_OK; ++i) { DXGI_ADAPTER_DESC1 d {}; if (SUCCEEDED (card->GetDesc1 (&d)) && d.VendorId == 0x10de) most = std::max (most, std::max (1, (int) (d.DedicatedVideoMemory >> 20))); card->Release(); }
    all->Release(); return most;
}
