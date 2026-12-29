/* Tetris Worlds (Xbox, Online Enabled, USA) - Linux and Windows host for the recompiled game.
 * Derived from xboxrecomp's templates/new-game (MIT).
 * Title ID 0x5451001C, XDK 5233, entry point 0x00085984. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <ucontext.h>
#endif

#include <xbox/xboxrecomp.h>
#include "compat.h"
#include "mods.h"
#include "recomp_types.h"

#define ENTRY_POINT 0x00085984u

extern void xbe_entry_point(void);
extern int  recomp_dispatch_init(void);
extern int  xbox_HostWindowMain(int (*guest_main)(void));
extern void xbox_path_init(const char *game_dir, const char *save_dir);
extern void xbox_OhciInit(void);
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;

static void print_guest(void)
{
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esi=%08X edi=%08X esp=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp);
    fprintf(stderr, "  recent indirect calls:");
    for (int i = 0; i < 16; i++)
        fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx + i) & 15]);
    fprintf(stderr, "\n");
    if (g_esp) {
        const uint32_t *sp = (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        fprintf(stderr, "  guest stack:");
        for (int i = 0; i < 32; i++)
            fprintf(stderr, "%s%08X", i % 8 ? " " : "\n    ", sp[i]);
        fprintf(stderr, "\n");
    }
}

#ifdef _WIN32
__declspec(dllexport) DWORD NvOptimusEnablement = 1;    /* laptops: the fast card */
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;

/* Emulated hardware registers: serviced, then the guest resumes. */
static LONG CALLBACK register_access(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if ((code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_SINGLE_STEP)
            && xbox_VehMmioFault(ep))
        return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Nobody else wanted it: say where. The offset is for addr2line. */
static LONG WINAPI crash_handler(EXCEPTION_POINTERS *ep)
{
    const EXCEPTION_RECORD *r = ep->ExceptionRecord;
    uintptr_t base = (uintptr_t)GetModuleHandleW(NULL), fault = 0;
    void *frames[32];
    int i, n;

    SetUnhandledExceptionFilter(NULL);
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
        fault = r->ExceptionInformation[1];
    fprintf(stderr, "\n[CRASH] exception %08lX at exe+0x%llx, %s host %p (guest 0x%08X)\n",
            r->ExceptionCode, (unsigned long long)((uintptr_t)r->ExceptionAddress - base),
            fault && r->ExceptionInformation[0] ? "writing" : "reading",
            (void *)fault, (uint32_t)(fault - (uintptr_t)g_xbox_mem_offset));
    print_guest();
    n = CaptureStackBackTrace(0, 32, frames, NULL);
    fprintf(stderr, "  native stack:");
    for (i = 0; i < n; i++)
        fprintf(stderr, " exe+0x%llx", (unsigned long long)((uintptr_t)frames[i] - base));
    fprintf(stderr, "\n");
    fflush(NULL);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void install_crash_handler(void)
{
    AddVectoredExceptionHandler(1, register_access);
    SetUnhandledExceptionFilter(crash_handler);
}

/* A program with a window has no console: keep the messages in a file. */
static void open_log(const char *game_dir)
{
    char path[4096 + 32], *real;
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);

    if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN)
        return;
    real = realpath(game_dir, NULL);
    if (!real)
        return;
    snprintf(path, sizeof path, "%s/../tetrisworlds.log", real);
    free(real);
    if (freopen(path, "w", stderr))
        dup2(fileno(stderr), 1);
}
#else
static void crash_handler(int sig, siginfo_t *si, void *ucv)
{
    uintptr_t fault = (uintptr_t)si->si_addr;
    ucontext_t *uc = ucv;
    void *pc = (void *)uc->uc_mcontext.gregs[REG_RIP];
    void *frames[32];
    Dl_info info;

    /* Emulated hardware registers: serviced, then the guest resumes. */
    if ((sig == SIGSEGV || sig == SIGBUS) && xbox_PosixMmioFault(ucv, fault))
        return;

    /* A second fault while reporting must kill us, not recurse. */
    signal(sig, SIG_DFL);
    fprintf(stderr, "\n[CRASH] %s at pc %p, %s host %p (guest 0x%08X)\n",
            strsignal(sig), pc,
            (uc->uc_mcontext.gregs[REG_ERR] & 2) ? "writing" : "reading",
            (void *)fault, (uint32_t)(fault - (uintptr_t)g_xbox_mem_offset));
    if (dladdr(pc, &info) && info.dli_sname)
        fprintf(stderr, "  in %s+0x%lx\n", info.dli_sname,
                (unsigned long)((char *)pc - (char *)info.dli_saddr));
    print_guest();
    fprintf(stderr, "  native stack:\n");
    backtrace_symbols_fd(frames, backtrace(frames, 32), STDERR_FILENO);
    raise(sig);
}

static void install_crash_handler(void)
{
    static uint8_t alt[256 * 1024];
    stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt };
    struct sigaction sa = { .sa_sigaction = crash_handler,
                            .sa_flags = SA_SIGINFO | SA_ONSTACK };
    sigaltstack(&ss, NULL);
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
}

#endif

static void *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    void *data = NULL;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0) {
        rewind(f);
        data = malloc((size_t)n);
        if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
        *size = (size_t)n;
    }
    fclose(f);
    return data;
}

static const char *s_game_dir = "game";

/* What this title needs from the runtime. Set in the environment to override. */
static void set_defaults(void)
{
    static const char *const defaults[][2] = {
        { "RECOMP_DVD_STRUCTURE", "1" },     /* XAPI's media check at boot */
        { "RECOMP_AC97_READY", "1" },        /* emulated sound hardware */
        { "RECOMP_USB", "1" },               /* controllers */
        { "RECOMP_KEYBOARD", "1" },          /* the keyboard too, as the first one */
        { "RECOMP_PB_EXEC", "1" },           /* run the title's GPU commands */
        /* Not "dma": with it D3D waits on a GPU interrupt the toolkit only
         * delivers on Windows, and the first screen never finishes. */
        { "RECOMP_PB_WALK", "scan" },
        { "RECOMP_VBLANK", "paced" },
        /* Without this, freed memory is never reused and the 64 MB graphics pool runs
         * dry after a few screens: the next vertex buffer lands at address 0, on top
         * of the command ring, and the game hangs. */
        { "RECOMP_HEAP_RECLAIM", "1" },
        { "RECOMP_D3D_DEVICE", "0x0014F1A8" }, /* D3D's device pointer */
        { "RECOMP_RASTER_SPANS", "1" },      /* faster CPU drawing, same picture */
        { "RECOMP_FB_WINDOW", "1" },
        { "RECOMP_GPU", "1" },               /* draw on the graphics card */
    };
    char dir[4096 + 16], *real = realpath(s_game_dir, NULL);

    for (size_t i = 0; i < sizeof defaults / sizeof defaults[0]; i++)
        setenv(defaults[i][0], defaults[i][1], 0);
    if (real) {                              /* saves/ beside the game folder */
        snprintf(dir, sizeof dir, "%s/../saves", real);
        setenv("RECOMP_SAVE_DIR", dir, 0);
        free(real);
    }
}

static int run_guest(void)
{
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n", g_apu_state ? "up" : "FAILED");
    }
    xbox_kernel_init();
    xbox_path_init(s_game_dir, getenv("RECOMP_SAVE_DIR"));
    xbox_kernel_bridge_init();
    xbox_OhciInit();                    /* inert unless RECOMP_USB is set */
    g_esp = XBOX_STACK_TOP;
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable, using binary search\n");
    xbox_WatchdogStart();               /* inert unless RECOMP_WATCHDOG_SECS is set */
    fprintf(stderr, "[BOOT] entering guest at 0x%08X, esp 0x%08X\n", ENTRY_POINT, g_esp);
    xbe_entry_point();
    fprintf(stderr, "[BOOT] guest returned\n");
    xbox_kernel_shutdown();
    return 0;
}

int main(int argc, char **argv)
{
    char path[4096];
    size_t size = 0;
    void *xbe;

    if (argc > 1) s_game_dir = argv[1];
#ifdef _WIN32
    if (argc < 2) {                     /* double-clicked: game/ is beside the program */
        wchar_t exe[4096], *slash;
        if (GetModuleFileNameW(NULL, exe, 4096) && (slash = wcsrchr(exe, L'\\'))) {
            *slash = 0;
            SetCurrentDirectoryW(exe);
        }
    }
    open_log(s_game_dir);
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    install_crash_handler();
    set_defaults();
    s_game_dir = mods_init(s_game_dir);

    snprintf(path, sizeof path, "%s/default.xbe", s_game_dir);
    xbe = read_file(path, &size);
    if (!xbe) {
#ifdef _WIN32
        MessageBoxW(NULL, L"The game's files were not found. The \"game\" folder must be beside "
                    L"tetrisworlds.exe.", L"Tetris Worlds", MB_ICONERROR);
#endif
        fprintf(stderr, "Cannot read %s\nusage: %s [game directory]\n", path, argv[0]);
        return 1;
    }
    /* Map guest memory before SDL and the GL driver claim address space. */
    if (!xbox_MemoryLayoutInit(xbe, size)) {
        fprintf(stderr, "Could not map the Xbox address space\n");
        return 1;
    }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    return xbox_HostWindowMain(run_guest);
}
