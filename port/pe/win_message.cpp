// FormatMessage: the words for an error number, and texts with %1 .. in them.
#include "win_crt.h"

namespace vp {
namespace pe {
namespace {

constexpr struct { uint32_t code; const char* text; } kTexts[] = {
    {0, "The operation completed successfully."}, {1, "Incorrect function."}, {2, "The system cannot find the file specified."}, {3, "The system cannot find the path specified."}, {4, "The system cannot open the file."},
    {5, "Access is denied."}, {6, "The handle is invalid."}, {8, "Not enough memory resources are available to process this command."}, {13, "The data is invalid."}, {14, "Not enough memory resources are available to complete this operation."},
    {15, "The system cannot find the drive specified."}, {18, "There are no more files."}, {21, "The device is not ready."}, {31, "A device attached to the system is not functioning."},
    {32, "The process cannot access the file because it is being used by another process."}, {33, "The process cannot access the file because another process has locked a portion of the file."}, {38, "Reached the end of the file."},
    {39, "The disk is full."}, {50, "The request is not supported."}, {53, "The network path was not found."}, {80, "The file exists."}, {82, "The directory or file cannot be created."}, {87, "The parameter is incorrect."},
    {109, "The pipe has been ended."}, {110, "The system cannot open the device or file specified."}, {111, "The file name is too long."}, {112, "There is not enough space on the disk."}, {120, "This function is not supported on this system."},
    {121, "The semaphore timeout period has expired."}, {122, "The data area passed to a system call is too small."}, {123, "The filename, directory name, or volume label syntax is incorrect."}, {126, "The specified module could not be found."},
    {127, "The specified procedure could not be found."}, {145, "The directory is not empty."}, {158, "The segment is already unlocked."}, {161, "The specified path is invalid."}, {170, "The requested resource is in use."},
    {183, "Cannot create a file when that file already exists."}, {193, "%1 is not a valid Win32 application."}, {203, "The system could not find the environment option that was entered."}, {206, "The filename or extension is too long."},
    {232, "The pipe is being closed."}, {233, "No process is on the other end of the pipe."}, {234, "More data is available."}, {258, "The wait operation timed out."}, {259, "No more data is available."}, {267, "The directory name is invalid."},
    {288, "Attempt to release mutex not owned by caller."}, {298, "Too many posts were made to a semaphore."}, {487, "Attempt to access invalid address."}, {995, "The I/O operation has been aborted because of either a thread exit or an application request."},
    {996, "Overlapped I/O event is not in a signaled state."}, {997, "Overlapped I/O operation is in progress."}, {998, "Invalid access to memory location."}, {1004, "Invalid flags."},
    {1113, "No mapping for the Unicode character exists in the target multi-byte code page."}, {1114, "A dynamic link library (DLL) initialization routine failed."}, {1117, "The request could not be performed because of an I/O device error."},
    {1168, "Element not found."}, {1223, "The operation was canceled by the user."}, {1314, "A required privilege is not held by the client."}, {1400, "Invalid window handle."}, {1407, "Cannot find window class."}, {1410, "Class already exists."},
    {1411, "Class does not exist."}, {1413, "Invalid index."}, {1444, "Invalid thread identifier."}, {1450, "Insufficient system resources exist to complete the requested service."}, {1455, "The paging file is too small for this operation to complete."},
    {1460, "This operation returned because the timeout period expired."}, {10013, "An attempt was made to access a socket in a way forbidden by its access permissions."}, {10035, "A non-blocking socket operation could not be completed immediately."},
    {10051, "A socket operation was attempted to an unreachable network."}, {10054, "An existing connection was forcibly closed by the remote host."}, {10061, "No connection could be made because the target machine actively refused it."},
    {11001, "No such host is known."}, {0x80004001, "Not implemented"}, {0x80004002, "No such interface supported"}, {0x80004003, "Invalid pointer"}, {0x80004004, "Operation aborted"}, {0x80004005, "Unspecified error"}, {0x8000ffff, "Catastrophic failure"},
    {0x80040154, "Class not registered"}, {0x800401f0, "CoInitialize has not been called."},
};
const char* text_of(uint32_t code) {
    if (code >> 16 == 0x8007) code &= 0xffff; // an error of Windows as an HRESULT
    for (const auto& t : kTexts) if (t.code == code) return t.text;
    return nullptr;
}

// One text with its inserts: %1 .. %99, each with the way to print it between ! !, and the marks for line ends and signs.
template <class C> void fill_in(Out<C>& o, const C* s, const uint64_t* args, bool plain, bool one_line) {
    for (; *s; s++) {
        if (*s == '\r' && s[1] == '\n') continue;
        if (*s == '\n') { one_line ? o.put(' ') : (o.put('\r'), o.put('\n')); continue; }
        if (*s != '%' || plain || !s[1]) { o.put(static_cast<uint32_t>(*s)); continue; }
        s++;
        if (*s == '0') return;
        if (*s == 'n') { o.put('\r'), o.put('\n'); continue; }
        if (*s == 'r' || *s == 't') { o.put(*s == 'r' ? '\r' : '\t'); continue; }
        if (*s < '1' || *s > '9') { o.put(*s == 'b' ? ' ' : static_cast<uint32_t>(*s)); continue; }
        size_t which = static_cast<size_t>(*s - '0');
        if (s[1] >= '0' && s[1] <= '9') which = which * 10 + static_cast<size_t>(*++s - '0');
        C how[32] = {'%', 's', 0};
        if (s[1] == '!') {
            size_t n = 1;
            for (s += 2; *s && *s != '!'; s++) if (n + 1 < sizeof how / sizeof *how) how[n++] = *s;
            how[n] = 0;
            if (!*s) s--;
        }
        if (args) print(o, how, args + which - 1, kWideMeansWide);
    }
}
template <class C> uint32_t format_message(uint32_t flags, const void* source, uint32_t code, uint32_t, C* out, uint32_t room, const void* args) {
    constexpr uint32_t kMakesRoom = 0x100, kPlain = 0x200, kFromText = 0x400, kFromSystem = 0x1000, kArray = 0x2000, kOneLine = 0xff, kNotFound = 317;
    C words[200];
    const C* text = static_cast<const C*>(source);
    if (!out || !(flags & (kFromText | kFromSystem))) return set_error(kErrBadParameter), 0;
    if (!(flags & kFromText)) {
        const char* const s = text_of(code);
        if (!s) return set_error(kNotFound), 0;
        const size_t n = recode(s, strlen(s), words, 190);
        words[n] = '\n', words[n + 1] = 0, text = words;
    }
    const uint64_t* const list = !args ? nullptr : flags & kArray ? static_cast<const uint64_t*>(args) : *static_cast<const uint64_t* const*>(args);
    const bool plain = flags & kPlain, one_line = (flags & kOneLine) == kOneLine;
    Out<C> o{nullptr, 0, 0};
    fill_in(o, text, list, plain, one_line);
    const size_t need = o.n + 1;
    C* to = out;
    if (flags & kMakesRoom) {
        to = static_cast<C*>(windows<void*, uint32_t, uint64_t>("LocalAlloc")(0, (need > room ? need : room) * sizeof(C)));
        if (!(*reinterpret_cast<C**>(out) = to)) return set_error(kErrNoMemory), 0;
    } else if (need > room) return room ? void(*out = 0) : void(), set_error(kErrTooSmall), 0;
    o = {to, need, 0};
    fill_in(o, text, list, plain, one_line);
    return to[o.n] = 0, static_cast<uint32_t>(o.n);
}

const Row kRows[] = {VP_ROW_AS("FormatMessageA", format_message<char>), VP_ROW_AS("FormatMessageW", format_message<wchar_t>)};
const Table kTable = table_of(kRows);

}

const Table* message_table() { return &kTable; }

}
}
