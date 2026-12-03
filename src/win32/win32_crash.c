/*
 * Windows SEH Crash Logger for Frogger (1997) Win32 Native Port.
 * Captures faulting EIP, access violation target, CPU registers, Frogger state,
 * stack backtrace, and an optional MiniDump so crashes never fail silently.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Frogger runtime globals for crash context */
extern unsigned long Game_map;
extern unsigned long Game_mode;
extern unsigned long Game_timer;
extern unsigned long Game_running;
extern unsigned long Checkpoints;
extern unsigned long Option_page_current;

typedef BOOL (WINAPI *PFN_MiniDumpWriteDump)(
    HANDLE, DWORD, HANDLE, int, void*, void*, void*);

static const char* exception_name(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:         return "EXCEPTION_ACCESS_VIOLATION";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_DATATYPE_MISALIGNMENT:    return "EXCEPTION_DATATYPE_MISALIGNMENT";
        case EXCEPTION_ILLEGAL_INSTRUCTION:      return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW:             return "EXCEPTION_INT_OVERFLOW";
        case EXCEPTION_STACK_OVERFLOW:           return "EXCEPTION_STACK_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION:         return "EXCEPTION_PRIV_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR:            return "EXCEPTION_IN_PAGE_ERROR";
        default:                                 return "UNKNOWN_EXCEPTION";
    }
}

static void write_minidump(EXCEPTION_POINTERS* ep) {
    HMODULE dbghelp = LoadLibraryA("dbghelp.dll");
    if (!dbghelp) return;
    PFN_MiniDumpWriteDump pWrite =
        (PFN_MiniDumpWriteDump)(void*)GetProcAddress(dbghelp, "MiniDumpWriteDump");
    if (pWrite) {
        HANDLE hFile = CreateFileA("frogger_crash.dmp", GENERIC_WRITE, 0, NULL,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            struct {
                DWORD               ThreadId;
                EXCEPTION_POINTERS* ExceptionPointers;
                BOOL                ClientPointers;
            } mei;
            mei.ThreadId          = GetCurrentThreadId();
            mei.ExceptionPointers = ep;
            mei.ClientPointers    = FALSE;
            pWrite(GetCurrentProcess(), GetCurrentProcessId(), hFile, 0 /* MiniDumpNormal */,
                   &mei, NULL, NULL);
            CloseHandle(hFile);
        }
    }
    FreeLibrary(dbghelp);
}

static void format_module_addr(void* addr, char* out, size_t out_sz) {
    HMODULE mod = NULL;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)addr, &mod) && mod) {
        char mod_path[MAX_PATH] = { 0 };
        GetModuleFileNameA(mod, mod_path, sizeof(mod_path));
        const char* base = strrchr(mod_path, '\\');
        base = base ? (base + 1) : mod_path;
        uintptr_t rva = (uintptr_t)addr - (uintptr_t)mod;
        snprintf(out, out_sz, "%s+0x%08lx (0x%08lx)", base, (unsigned long)rva,
                 (unsigned long)(uintptr_t)addr);
    } else {
        snprintf(out, out_sz, "0x%08lx", (unsigned long)(uintptr_t)addr);
    }
}

static LONG WINAPI frogger_crash_filter(EXCEPTION_POINTERS* ep) {
    DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
    void* addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : NULL;

    char loc[320];
    format_module_addr(addr, loc, sizeof(loc));

    char report[4096];
    size_t n = 0;
    size_t cap = sizeof(report);
    int w;
#define APPEND_FMT(...) do { \
    if (n < cap - 1) { \
        w = snprintf(report + n, cap - n, __VA_ARGS__); \
        if (w > 0) { \
            if ((size_t)w >= cap - n) n = cap - 1; \
            else n += (size_t)w; \
        } \
    } \
} while (0)

    APPEND_FMT("=== FROGGER (1997) WIN32 CRASH REPORT ===\n"
               "Exception : 0x%08lx (%s)\n"
               "Fault EIP : %s\n",
               (unsigned long)code, exception_name(code), loc);

    if (code == EXCEPTION_ACCESS_VIOLATION && ep && ep->ExceptionRecord &&
        ep->ExceptionRecord->NumberParameters >= 2) {
        ULONG_PTR op  = ep->ExceptionRecord->ExceptionInformation[0];
        ULONG_PTR ptr = ep->ExceptionRecord->ExceptionInformation[1];
        const char* op_str = (op == 0) ? "READ" : (op == 1) ? "WRITE" : "EXEC";
        APPEND_FMT("Access    : %s at address 0x%08lx\n",
                   op_str, (unsigned long)ptr);
    }

    APPEND_FMT("Game State: Option_page=%lu Game_running=%lu Game_map=%lu "
               "Game_mode=%lu Checkpoints=0x%02lx Game_timer=%lu\n",
               Option_page_current, Game_running, Game_map,
               Game_mode, Checkpoints, Game_timer);

#if defined(_M_IX86) || defined(__i386__)
    if (ep && ep->ContextRecord) {
        CONTEXT* c = ep->ContextRecord;
        APPEND_FMT("Registers : EAX=%08lx EBX=%08lx ECX=%08lx EDX=%08lx\n"
                   "            ESI=%08lx EDI=%08lx EBP=%08lx ESP=%08lx EIP=%08lx\n",
                   (unsigned long)c->Eax, (unsigned long)c->Ebx,
                   (unsigned long)c->Ecx, (unsigned long)c->Edx,
                   (unsigned long)c->Esi, (unsigned long)c->Edi,
                   (unsigned long)c->Ebp, (unsigned long)c->Esp,
                   (unsigned long)c->Eip);
    }
#endif

    void* frames[32];
    USHORT count = CaptureStackBackTrace(0, 32, frames, NULL);
    APPEND_FMT("Backtrace (%u frames):\n", (unsigned)count);
    for (USHORT i = 0; i < count && n < cap - 160; i++) {
        char fl[320];
        format_module_addr(frames[i], fl, sizeof(fl));
        APPEND_FMT("  #%02u %s\n", (unsigned)i, fl);
    }
#undef APPEND_FMT

    fprintf(stderr, "\n%s\n", report);
    fflush(stderr);

    FILE* f = fopen("frogger_crash.log", "wb");
    if (f) {
        fwrite(report, 1, strlen(report), f);
        fclose(f);
    }

    write_minidump(ep);

    /* Best-effort atomic emergency save of unlocked level progress (once, non-reentrant) */
    {
        static volatile LONG s_crash_save_once = 0;
        extern void FroggerWin32_EmergencyCrashSave(void);
        if (InterlockedExchange(&s_crash_save_once, 1) == 0) {
            FroggerWin32_EmergencyCrashSave();
        }
    }

    return EXCEPTION_EXECUTE_HANDLER;
}

void FroggerWin32_InstallCrashHandler(void) {
    SetUnhandledExceptionFilter(frogger_crash_filter);
}

#else
void FroggerWin32_InstallCrashHandler(void) {}
#endif
