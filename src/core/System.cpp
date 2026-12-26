#include "System.h"
#include <set>
#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>

namespace yosegi
{
/** Quotes one argument the way Windows programs take their command line apart again. */
static juce::String quoted (const juce::String& a)
{
    if (a.isNotEmpty() && ! a.containsAnyOf (" \t\"")) return a; juce::String o ("\""); int slashes = 0;
    for (auto p = a.getCharPointer(); ! p.isEmpty();) { const auto c = p.getAndAdvance(); if (c == '\\') { ++slashes; o << '\\'; continue; } if (c == '"') o << juce::String::repeatedString ("\\", slashes + 1); slashes = 0; o << juce::String::charToString (c); }
    return o + juce::String::repeatedString ("\\", slashes) + "\"";
}

Process::Process (const juce::StringArray& args, const ProcessNeeds& needs)
{
    // A name without a folder would be looked for in the current folder too, which may be one that somebody was sent.
    if (args.isEmpty() || ! juce::File::isAbsolutePath (args[0]) || ! juce::File (args[0]).existsAsFile()) { why = Failure::notFound; return; } const auto program = juce::File (args[0]); const int fault = testFault;
    // It belongs to a group from its first moment, and so does what it starts. The group is held together, ends together, and ends with Yosegi, even when that is ended itself. Without a group nothing is started, because nobody could promise that it ever ends.
    group = fault == 1 ? nullptr : CreateJobObjectW (nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION l {}; l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION; /* a crash is an end, and not a window that waits for somebody */ why = Failure::notContained;
    if (needs.memory > 0) { l.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY; l.ProcessMemoryLimit = (SIZE_T) needs.memory; } if (needs.programs > 0) { l.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS; l.BasicLimitInformation.ActiveProcessLimit = (DWORD) needs.programs; }
    if (! group) return; if (fault == 2 || ! SetInformationJobObject (group, JobObjectExtendedLimitInformation, &l, sizeof (l))) { CloseHandle (group); group = nullptr; return; }
    SECURITY_ATTRIBUTES open { sizeof (SECURITY_ATTRIBUTES), nullptr, TRUE }; HANDLE in = nullptr, out = nullptr; const bool silent = ! needs.handles.empty(); if (! silent) { if (! CreatePipe (&in, &out, &open, 0)) { why = Failure::notStarted; return; } SetHandleInformation (in, HANDLE_FLAG_INHERIT, 0); } HANDLE none = CreateFileW (L"NUL", GENERIC_READ | (silent ? GENERIC_WRITE : 0u), FILE_SHARE_READ | FILE_SHARE_WRITE, &open, OPEN_EXISTING, 0, nullptr);
    juce::StringArray q; for (auto& a : args) q.add (quoted (a)); const auto line = q.joinIntoString (" "); std::vector<wchar_t> text (line.toWideCharPointer(), line.toWideCharPointer() + wcslen (line.toWideCharPointer()) + 1);
    // The program gets these handles and no others, so it cannot hold on to files or pipes that belong to something else.
    std::vector<HANDLE> given { none }; if (silent) given.insert (given.end(), needs.handles.begin(), needs.handles.end()); else given.push_back (out); HANDLE groups[] { group }; SIZE_T size = 0; InitializeProcThreadAttributeList (nullptr, 2, 0, &size); std::vector<char> room (size); auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (room.data()); bool ok = none != INVALID_HANDLE_VALUE && list != nullptr && InitializeProcThreadAttributeList (list, 2, 0, &size) != FALSE; const bool made = ok;
    ok = ok && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given.data(), given.size() * sizeof (HANDLE), nullptr, nullptr) && UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, groups, sizeof (groups), nullptr, nullptr);
    STARTUPINFOEXW s {}; s.StartupInfo.cb = sizeof (s); s.StartupInfo.dwFlags = STARTF_USESTDHANDLES; s.StartupInfo.hStdInput = none; s.StartupInfo.hStdOutput = s.StartupInfo.hStdError = silent ? none : out; s.lpAttributeList = list; PROCESS_INFORMATION p {};
    ok = ok && CreateProcessW (program.getFullPathName().toWideCharPointer(), text.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, program.getParentDirectory().getFullPathName().toWideCharPointer(), &s.StartupInfo, &p) != FALSE;
    auto shut = [] (HANDLE h) { if (h) CloseHandle (h); }; if (made) DeleteProcThreadAttributeList (list); shut (out); if (none != INVALID_HANDLE_VALUE) CloseHandle (none); if (! ok) { shut (in); why = Failure::notStarted; return; }
    // It stands still until it is certain that it is where it belongs.
    BOOL inside = FALSE; const bool held_ = fault != 3 && IsProcessInJob (p.hProcess, group, &inside) && inside; if (! held_ || ResumeThread (p.hThread) == (DWORD) -1) { TerminateProcess (p.hProcess, 1); WaitForSingleObject (p.hProcess, 5000); CloseHandle (p.hThread); CloseHandle (p.hProcess); shut (in); if (held_) why = Failure::notStarted; return; }
    CloseHandle (p.hThread); process = p.hProcess; pipe = in; why = Failure::none;
}
Process::~Process() { if (process) { kill(); if (pipe) CloseHandle (pipe); CloseHandle (process); } if (group) CloseHandle (group); }

int Process::read (char* to, int size, int ms)
{
    for (const auto start = juce::Time::getMillisecondCounter();;)
    {
        // Asking first whether it has ended means that what it wrote last is still seen.
        const bool over = WaitForSingleObject (process, 0) == WAIT_OBJECT_0; DWORD there = 0, got = 0; if (! PeekNamedPipe (pipe, nullptr, 0, nullptr, &there, nullptr)) return -1;
        if (there > 0) return ReadFile (pipe, to, std::min (there, (DWORD) size), &got, nullptr) ? (int) got : -1;
        if (over) return -1; if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return 0; WaitForSingleObject (process, 5);
    }
}
/** The programs in a group, the one that began it first. */
static std::vector<DWORD> membersOf (HANDLE group)
{
    std::vector<ULONG_PTR> room (2 + 1024); auto* l = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*> (room.data()); std::vector<DWORD> r; if (QueryInformationJobObject (group, JobObjectBasicProcessIdList, l, (DWORD) (room.size() * sizeof (ULONG_PTR)), nullptr)) for (DWORD i = 0; i < l->NumberOfProcessIdsInList; ++i) r.push_back ((DWORD) l->ProcessIdList[i]); return r;
}
void Process::hold (bool on)
{
    // Windows has no documented call that holds a whole program. This one has been there since XP, and debuggers rely on it.
    using Call = LONG (NTAPI*) (HANDLE); static const auto find = [] (const char* n) { const auto dll = GetModuleHandleW (L"ntdll.dll"); return dll ? reinterpret_cast<Call> (reinterpret_cast<void*> (GetProcAddress (dll, n))) : nullptr; }; static const Call stop = find ("NtSuspendProcess"), go = find ("NtResumeProcess");
    if (on == ! held.empty() || ! process || ! stop || ! go) return; if (! on) { for (auto* h : held) { go (h); CloseHandle (h); } held.clear(); return; }
    // Python for one is started by a small program that only waits for the real one. While some are being held, another may still have started one more, so this looks again until there is nobody new.
    std::set<DWORD> done; for (bool more = true; more;) { more = false; for (DWORD id : membersOf (group)) if (done.insert (id).second) if (HANDLE h = OpenProcess (PROCESS_SUSPEND_RESUME, FALSE, id)) { stop (h); held.push_back (h); more = true; } }
}
int Process::members() const { return group ? (int) membersOf (group).size() : 0; }
std::vector<int> Process::ids() const { std::vector<int> r; if (group) for (const auto id : membersOf (group)) r.push_back ((int) id); return r; }
void Process::kill()
{
    if (! process) return; TerminateJobObject (group, 1); for (auto* h : held) CloseHandle (h); held.clear(); WaitForSingleObject (process, 5000);
    for (int i = 0; i < 1000 && ! membersOf (group).empty(); ++i) Sleep (5);
}
juce::uint32 Process::exitCode (int ms) { DWORD code = 1; if (WaitForSingleObject (process, (DWORD) ms) != WAIT_OBJECT_0) return 1; GetExitCodeProcess (process, &code); return code; }

juce::uint32 readWhole (const juce::File& f, juce::MemoryBlock& to, juce::int64 most)
{
    auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); if (h == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError());
    LARGE_INTEGER size {}; juce::uint32 e = GetFileSizeEx (h, &size) ? 0u : std::max (1u, (juce::uint32) GetLastError()); if (e == 0 && size.QuadPart > most) e = ERROR_FILE_TOO_LARGE; if (e == 0) to.setSize ((size_t) size.QuadPart);
    for (juce::int64 at = 0; e == 0 && at < size.QuadPart;) { DWORD got = 0; if (! ReadFile (h, static_cast<char*> (to.getData()) + at, (DWORD) std::min<juce::int64> (size.QuadPart - at, 1 << 24), &got, nullptr)) e = std::max (1u, (juce::uint32) GetLastError()); else if (got == 0) { to.setSize ((size_t) at); break; } at += got; }
    CloseHandle (h); return e;
}
static void sound (NTSTATUS s) { if (s < 0) throw std::runtime_error ("Windows cannot calculate a checksum"); }
Sha256::Sha256() { BCRYPT_HASH_HANDLE h = nullptr; sound (BCryptCreateHash (BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0)); hash = h; }
Sha256::~Sha256() { if (hash) BCryptDestroyHash (hash); }
void Sha256::add (const void* d, size_t n) { auto* p = static_cast<UCHAR*> (const_cast<void*> (d)); while (n > 0) { const auto k = (ULONG) std::min<size_t> (n, 1 << 30); sound (BCryptHashData (hash, p, k, 0)); p += k; n -= k; } }
juce::String Sha256::text() { std::array<UCHAR, 32> d {}; sound (BCryptFinishHash (hash, d.data(), (ULONG) d.size(), 0)); return juce::String::toHexString (d.data(), (int) d.size(), 0); }

FileGuard::FileGuard (const juce::File& f, bool mayBeReplaced) { auto* h = CreateFileW (f.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ | (mayBeReplaced ? FILE_SHARE_DELETE : 0u), nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) error = std::max (1u, (juce::uint32) GetLastError()); else handle = h; }
FileGuard::~FileGuard() { if (handle) CloseHandle (handle); }
SaveLock::SaveLock (const juce::File& target, int ms)
{
    // Nobody else can open it while it is open here. That is also true on a network drive, and it goes away with the program, so one that was left behind keeps nobody out.
    const auto f = target.getSiblingFile ("~" + target.getFileName() + ".lock").getFullPathName(); for (const auto start = juce::Time::getMillisecondCounter();;)
    {
        auto* h = CreateFileW (f.toWideCharPointer(), GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr); if (h != INVALID_HANDLE_VALUE) { handle = h; error = 0; return; }
        error = std::max (1u, (juce::uint32) GetLastError()); if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED /* also while the last one is being removed */) return; if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) ms) return; Sleep (10);
    }
}
SaveLock::~SaveLock() { if (handle) CloseHandle (handle); }

bool moveToNew (const juce::File& from, const juce::File& to) { return MoveFileExW (from.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(), MOVEFILE_WRITE_THROUGH) != FALSE; }
juce::uint32 lastFileError() { return GetLastError(); }
/** Gives a new file what the one before had besides its content: when it was made, and who may do what with it, where that does not come from the folder. */
static void takeAfter (const juce::String& from, const juce::String& to)
{
    PACL list = nullptr; PSECURITY_DESCRIPTOR d = nullptr; if (GetNamedSecurityInfoW (from.toWideCharPointer(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &list, nullptr, &d) == ERROR_SUCCESS)
    {
        SECURITY_DESCRIPTOR_CONTROL c = 0; DWORD v = 0; GetSecurityDescriptorControl (d, &c, &v); const bool own = (c & SE_DACL_PROTECTED) != 0; bool given = own; for (DWORD i = 0; list && i < list->AceCount; ++i) if (void* e = nullptr; GetAce (list, i, &e)) given |= ! (static_cast<ACE_HEADER*> (e)->AceFlags & INHERITED_ACE);
        if (given) { auto name = std::vector<wchar_t> (to.toWideCharPointer(), to.toWideCharPointer() + wcslen (to.toWideCharPointer()) + 1); SetNamedSecurityInfoW (name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | (own ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION), nullptr, nullptr, list, nullptr); } LocalFree (d);
    }
    auto open = [] (const juce::String& f, DWORD access) { return CreateFileW (f.toWideCharPointer(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); }; auto *x = open (from, FILE_READ_ATTRIBUTES), *y = open (to, FILE_WRITE_ATTRIBUTES); FILETIME made {}; if (x != INVALID_HANDLE_VALUE && y != INVALID_HANDLE_VALUE && GetFileTime (x, &made, nullptr, nullptr)) SetFileTime (y, &made, nullptr, nullptr); for (auto* h : { x, y }) if (h != INVALID_HANDLE_VALUE) CloseHandle (h);
}
/** Renames over another file in one step, even while somebody reads that. Returns 0, or what Windows says is wrong. */
static juce::uint32 renameOver (const juce::String& from, const juce::String& to)
{
    auto* h = CreateFileW (from.toWideCharPointer(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return std::max (1u, (juce::uint32) GetLastError());
    const auto* name = to.toWideCharPointer(); const auto bytes = wcslen (name) * sizeof (wchar_t); std::vector<juce::uint64> room ((sizeof (FILE_RENAME_INFO) + bytes) / 8 + 1); auto* r = reinterpret_cast<FILE_RENAME_INFO*> (room.data()); r->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS; r->FileNameLength = (DWORD) bytes; std::memcpy (r->FileName, name, bytes);
    const auto e = SetFileInformationByHandle (h, FileRenameInfoEx, r, (DWORD) (room.size() * 8)) ? 0u : std::max (1u, (juce::uint32) GetLastError()); if (! e) FlushFileBuffers (h); CloseHandle (h); return e;
}
juce::uint32 moveOver (const juce::File& from, const juce::File& to, int tries)
{
    // ReplaceFile would keep all that by itself. But it moves the old file away first and the new one in after that, and a program that ends in between leaves none. This is one step.
    const auto a = from.getFullPathName(), b = to.getFullPathName(); if (to.existsAsFile()) takeAfter (b, a); juce::uint32 e = 0;
    for (int i = 0; i < std::max (1, tries); ++i)
    {
        // Network drives and memory sticks may not know the first way. The second is one step as well, but nobody may have the file open.
        if (i > 0) Sleep (100); if (renameOver (a, b) == 0) return 0; if (MoveFileExW (a.toWideCharPointer(), b.toWideCharPointer(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0; e = GetLastError(); if (! from.existsAsFile()) break;
        // It is not allowed either way, but somebody who has the file open is worth saying.
        if (e == ERROR_ACCESS_DENIED) { auto* h = CreateFileW (b.toWideCharPointer(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (h != INVALID_HANDLE_VALUE) CloseHandle (h); else if (GetLastError() == ERROR_SHARING_VIOLATION) e = ERROR_SHARING_VIOLATION; }
    }
    return e ? e : 1;
}
juce::File moveToFree (const juce::File& from, const juce::File& folder, const juce::String& name, const juce::String& ext)
{
    // Looking first and writing then would leave a moment in which somebody else can take the name.
    for (int i = 1; i < 10000; ++i) { const auto to = folder.getChildFile (name + (i > 1 ? " (" + juce::String (i) + ")" : juce::String()) + ext); if (moveToNew (from, to)) return to; const auto e = GetLastError(); if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS && ! to.exists()) { SetLastError (e); break; } } return {};
}
juce::String fileProblem (juce::uint32 e)
{
    switch (e)
    {
        case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: case ERROR_DISK_QUOTA_EXCEEDED: return "The disk is full"; case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case ERROR_USER_MAPPED_FILE: return "Another program is using the file";
        case ERROR_ACCESS_DENIED: return "Windows does not allow writing there, or the file is read-only"; case ERROR_WRITE_PROTECT: return "The disk is write-protected"; case ERROR_PATH_NOT_FOUND: case ERROR_FILE_NOT_FOUND: case ERROR_INVALID_DRIVE: case ERROR_NOT_READY: return "The folder is not there"; case ERROR_FILENAME_EXCED_RANGE: return "The name is too long"; case ERROR_FILE_TOO_LARGE: return "The file is too large"; case ERROR_INVALID_NAME: return "Windows does not allow this name";
        case ERROR_BAD_NETPATH: case ERROR_BAD_NET_NAME: case ERROR_NETNAME_DELETED: case ERROR_NETWORK_UNREACHABLE: case ERROR_UNEXP_NET_ERR: return "The network drive does not answer"; default: break;
    }
    if (e >= 358 && e <= 404) return "The cloud folder does not let go of the file"; /* ERROR_CLOUD_FILE_... */ return e > 1 ? "Windows reports error " + juce::String ((int) e) : juce::String ("The file could not be written");
}
} // namespace yosegi
