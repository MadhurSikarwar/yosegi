// What the installer does before anything else, even before JUCE makes its first object.
// It is started in the folder for downloads, and Windows looks for libraries beside a program first. Whoever can put a file there could have it loaded by whichever installer is started next. Those that a program is linked with are taken care of by /DEPENDENTLOADFLAG in CMakeLists.txt, and this is for all that are asked for later. The installer needs none but those of Windows.
extern "C" __declspec (dllimport) int __stdcall SetDefaultDllDirectories (unsigned long);

#pragma warning(disable : 4073) // that is what it is for
#pragma init_seg(lib)
namespace { [[maybe_unused]] const int onlyFromWindows = SetDefaultDllDirectories (0x800 /* System32 */); }
