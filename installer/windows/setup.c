/* The Windows installer's window, and the file it all comes in.
 *
 * make_windows_installer.sh appends to this program: the files of a Python
 * (stored as they are), an archive with everything else, which that Python
 * unpacks, and a trailer that says where they are. They go to a temporary
 * folder. The work is done by engine_windows.py there, which is started for
 * each question and answers in lines of text (see its first lines).
 *
 * The same program without anything appended is the uninstaller, copied to the
 * game's folder as Uninstall.exe.
 */
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

#define NAME      L"Tetris Worlds"
#define TITLE     L"Tetris Worlds Installer"
#define PROGRAM   L"tetrisworlds.exe"
#define UNINSTALL L"Uninstall.exe"
#define MARKER    L".tetrisworlds-install.json"
#define REG_KEY   L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\TetrisWorldsRecompiled"
#define LONGPATH  4096
#define MAXSTEPS  12

/* The end of the file, after what is appended. */
#pragma pack(push, 1)
typedef struct {
    char magic[8];              /* "TWSETUP1" */
    uint64_t start;             /* where the appended part begins: this program's own size */
    uint64_t files;             /* number of stored files, which come first */
    uint64_t archive;           /* length of the archive, which comes after them */
} Trailer;
/* before each stored file: uint32 length of name, uint64 length, name in UTF-8 */
#pragma pack(pop)

enum { ID_IMAGE = 100, ID_FOLDER, ID_DEST, ID_MENU, ID_DESKTOP, ID_MAIN, ID_SECOND };
enum { WM_READY = WM_APP, WM_LINE, WM_ENDED };
enum { SETUP, INSTALLING, DONE, FAILED };

typedef struct {                /* one run of engine_windows.py */
    int kind, number;
    HANDLE in;                  /* its stdin */
    int answered;
} Task;
enum { CHECK, WHERE, INSTALL };

static HINSTANCE g_inst;
static HWND g_win, g_heading, g_source_title, g_source, g_image, g_folder, g_dest_title, g_dest,
            g_change, g_menu, g_desktop, g_bar, g_detail, g_main, g_second, g_steps[MAXSTEPS];
static HFONT g_font, g_bold, g_large;
static HANDLE g_job;
static UINT g_dpi = 96;
static int g_page = SETUP, g_ready, g_source_ok, g_dest_ok, g_updating, g_source_error, g_dest_error;
static int g_step_count, g_step, g_checks[3], g_cancelling, g_closing, g_log_helps;
static Task *g_install;
static wchar_t g_temp[MAX_PATH], g_source_path[LONGPATH], g_dest_path[LONGPATH],
               g_result[LONGPATH], g_step_names[MAXSTEPS][80];
static BOOL (WINAPI *p_AdjustForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);

static int px(int n) { return MulDiv(n, g_dpi, 96); }

static void complain(const wchar_t *text)
{
    MessageBoxW(g_win, text, TITLE, MB_OK | MB_ICONERROR);
}

/* ── Unpacking ──────────────────────────────────────────────────────────── */

static int copy_part(HANDLE from, const wchar_t *path, uint64_t left)
{
    static char data[1 << 18];
    HANDLE to = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok = to != INVALID_HANDLE_VALUE;

    while (ok && left) {
        DWORD n = left < sizeof data ? (DWORD)left : (DWORD)sizeof data, got, put;
        ok = ReadFile(from, data, n, &got, NULL) && got == n
             && WriteFile(to, data, n, &put, NULL) && put == n;
        left -= n;
    }
    if (to != INVALID_HANDLE_VALUE)
        CloseHandle(to);
    return ok;
}

/* Runs a command line without a window and waits; its exit code. */
static DWORD run_and_wait(wchar_t *command, const wchar_t *folder)
{
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    DWORD code = 1;

    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        NULL, folder, &si, &pi))
        return 1;
    AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

static int read_trailer(HANDLE f, Trailer *t)
{
    LARGE_INTEGER at;
    DWORD got;

    at.QuadPart = -(LONGLONG)sizeof *t;
    return SetFilePointerEx(f, at, NULL, FILE_END) && ReadFile(f, t, sizeof *t, &got, NULL)
           && got == sizeof *t && !memcmp(t->magic, "TWSETUP1", 8);
}

static HANDLE open_self(void)
{
    wchar_t self[LONGPATH];
    GetModuleFileNameW(NULL, self, LONGPATH);
    return CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

static int unpack(void)
{
    wchar_t path[MAX_PATH * 2], command[LONGPATH];
    HANDLE f = open_self();
    LARGE_INTEGER at;
    Trailer t;
    int ok = f != INVALID_HANDLE_VALUE && read_trailer(f, &t);

    at.QuadPart = ok ? (LONGLONG)t.start : 0;
    ok = ok && SetFilePointerEx(f, at, NULL, FILE_BEGIN);
    for (uint64_t i = 0; ok && i < t.files; i++) {
        uint32_t name_length;
        uint64_t length;
        char name[512];
        wchar_t wide[512];
        DWORD got;

        ok = ReadFile(f, &name_length, 4, &got, NULL) && got == 4
             && ReadFile(f, &length, 8, &got, NULL) && got == 8 && name_length < sizeof name
             && ReadFile(f, name, name_length, &got, NULL) && got == name_length;
        if (!ok)
            break;
        name[name_length] = 0;
        MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, 512);
        swprintf(path, MAX_PATH * 2, L"%ls\\%ls", g_temp, wide);
        for (wchar_t *p = path + wcslen(g_temp) + 1; *p; p++)
            if (*p == L'/') {           /* the folders come with the names */
                *p = 0;
                CreateDirectoryW(path, NULL);
                *p = L'\\';
            }
        ok = copy_part(f, path, length);
    }
    swprintf(path, MAX_PATH * 2, L"%ls\\rest.tar.xz", g_temp);
    ok = ok && copy_part(f, path, t.archive);
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
    if (!ok)
        return 0;
    swprintf(command, LONGPATH, L"\"%ls\\python\\python.exe\" -s -B -c \"import tarfile;"
             L"tarfile.open('rest.tar.xz').extractall('.', filter='fully_trusted')\"", g_temp);
    ok = !run_and_wait(command, g_temp);
    DeleteFileW(path);
    return ok;
}

static unsigned __stdcall unpack_thread(void *unused)
{
    (void)unused;
    PostMessageW(g_win, WM_READY, unpack(), 0);
    return 0;
}

/* Takes a folder away with everything in it. Links are removed, not followed. */
static void remove_tree(const wchar_t *folder)
{
    wchar_t path[LONGPATH];
    WIN32_FIND_DATAW d;
    HANDLE h;

    swprintf(path, LONGPATH, L"%ls\\*", folder);
    h = FindFirstFileW(path, &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L".."))
                continue;
            swprintf(path, LONGPATH, L"%ls\\%ls", folder, d.cFileName);
            if (d.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(path, d.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileW(path);
            else if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                RemoveDirectoryW(path);
            else
                remove_tree(path);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    RemoveDirectoryW(folder);
}

/* ── Asking engine_windows.py ───────────────────────────────────────────── */

typedef struct { Task *task; HANDLE out, process; } Reader;

static unsigned __stdcall read_answers(void *arg)
{
    Reader r = *(Reader *)arg;
    char data[8192], *end;
    size_t have = 0;
    DWORD got;

    free(arg);
    while (ReadFile(r.out, data + have, (DWORD)(sizeof data - 1 - have), &got, NULL) && got) {
        have += got;
        data[have] = 0;
        while ((end = strchr(data, '\n')) || have == sizeof data - 1) {
            size_t used = end ? (size_t)(end - data) + 1 : have;
            wchar_t *line = calloc(sizeof data, sizeof *line);
            if (end)
                *end = 0;
            if (line) {
                size_t n = MultiByteToWideChar(CP_UTF8, 0, data, -1, line, sizeof data);
                while (n && (!line[n - 1] || line[n - 1] == L'\r'))
                    line[--n] = 0;
                PostMessageW(g_win, WM_LINE, (WPARAM)r.task, (LPARAM)line);
            }
            have -= used;
            memmove(data, data + used, have + 1);
        }
    }
    WaitForSingleObject(r.process, INFINITE);
    CloseHandle(r.process);
    CloseHandle(r.out);
    PostMessageW(g_win, WM_ENDED, (WPARAM)r.task, 0);
    return 0;
}

/* A command line argument, quoted the way programs take them apart. */
static void add_argument(wchar_t *command, const wchar_t *arg)
{
    wchar_t *p = command + wcslen(command);
    *p++ = L' ';
    *p++ = L'"';
    for (;;) {
        int slashes = 0;
        while (*arg == L'\\') { slashes++; arg++; }
        if (!*arg || *arg == L'"')
            slashes = slashes * 2 + (*arg == L'"');
        while (slashes--)
            *p++ = L'\\';
        if (!*arg)
            break;
        *p++ = *arg++;
    }
    *p++ = L'"';
    *p = 0;
}

static Task *ask(int kind, const wchar_t *verb, const wchar_t *a, const wchar_t *b)
{
    static wchar_t command[LONGPATH * 4];
    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES };
    PROCESS_INFORMATION pi;
    HANDLE out_read, out_write, in_read, in_write;
    Task *task = calloc(1, sizeof *task);
    Reader *r = calloc(1, sizeof *r);

    task->kind = kind;
    task->number = ++g_checks[kind];
    swprintf(command, LONGPATH, L"\"%ls\\python\\python.exe\" -s -B \"%ls\\top\\engine_windows.py\" %ls",
             g_temp, g_temp, verb);
    add_argument(command, a);
    if (b)
        add_argument(command, b);
    CreatePipe(&out_read, &out_write, &inherit, 0);
    CreatePipe(&in_read, &in_write, &inherit, 0);
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    si.hStdInput = in_read;
    si.hStdOutput = si.hStdError = out_write;
    task->in = in_write;
    r->task = task;
    r->out = out_read;
    /* its own console, unseen, which what it starts uses too */
    if (CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                       NULL, g_temp, &si, &pi)) {
        AssignProcessToJobObject(g_job, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        r->process = pi.hProcess;
        CloseHandle(out_write);
        CloseHandle(in_read);
        CloseHandle((HANDLE)_beginthreadex(NULL, 0, read_answers, r, 0, NULL));
    } else {
        CloseHandle(out_write);
        CloseHandle(in_read);
        CloseHandle(out_read);
        free(r);
        PostMessageW(g_win, WM_ENDED, (WPARAM)task, 0);
    }
    return task;
}

/* ── Shortcuts and the entry in Windows' list of programs ───────────────── */

static int shortcut_path(int folder, wchar_t *path)
{
    if (FAILED(SHGetFolderPathW(NULL, folder | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, path)))
        return 0;
    wcscat(path, L"\\" NAME L".lnk");
    return 1;
}

static void make_shortcut(int folder, const wchar_t *dest)
{
    wchar_t link[MAX_PATH + 32], target[LONGPATH];
    IShellLinkW *l;
    IPersistFile *f;

    if (!shortcut_path(folder, link)
        || FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l)))
        return;
    swprintf(target, LONGPATH, L"%ls\\" PROGRAM, dest);
    IShellLinkW_SetPath(l, target);
    IShellLinkW_SetWorkingDirectory(l, dest);
    if (SUCCEEDED(IShellLinkW_QueryInterface(l, &IID_IPersistFile, (void **)&f))) {
        IPersistFile_Save(f, link, TRUE);
        IPersistFile_Release(f);
    }
    IShellLinkW_Release(l);
}

/* Whether the shortcut starts the game in this folder: another install's stays. */
static int shortcut_is_for(const wchar_t *link, const wchar_t *dest)
{
    wchar_t target[MAX_PATH] = L"", wanted[LONGPATH];
    IShellLinkW *l;
    IPersistFile *f;

    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l)))
        return 0;
    if (SUCCEEDED(IShellLinkW_QueryInterface(l, &IID_IPersistFile, (void **)&f))) {
        if (SUCCEEDED(IPersistFile_Load(f, link, STGM_READ)))
            IShellLinkW_GetPath(l, target, MAX_PATH, NULL, 0);
        IPersistFile_Release(f);
    }
    IShellLinkW_Release(l);
    swprintf(wanted, LONGPATH, L"%ls\\" PROGRAM, dest);
    return !_wcsicmp(target, wanted);
}

static void put_value(HKEY key, const wchar_t *name, const wchar_t *text)
{
    RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)text, (DWORD)((wcslen(text) + 1) * sizeof *text));
}

static void add_to_windows(const wchar_t *dest)
{
    wchar_t path[LONGPATH], command[LONGPATH];
    HANDLE f = open_self();
    HKEY key;
    Trailer t;
    LARGE_INTEGER at = { 0 };
    DWORD one = 1, size = 600 * 1024;

    swprintf(path, LONGPATH, L"%ls\\" UNINSTALL, dest);
    DeleteFileW(path);
    if (f != INVALID_HANDLE_VALUE) {
        if (read_trailer(f, &t) && SetFilePointerEx(f, at, NULL, FILE_BEGIN))
            copy_part(f, path, t.start);
        CloseHandle(f);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL))
        return;
    swprintf(command, LONGPATH, L"\"%ls\"", path);
    put_value(key, L"UninstallString", command);
    put_value(key, L"InstallLocation", dest);
    put_value(key, L"DisplayName", NAME);
    put_value(key, L"Publisher", L"tetrisworlds-recomp");
    swprintf(path, LONGPATH, L"%ls\\" PROGRAM, dest);
    put_value(key, L"DisplayIcon", path);
    RegSetValueExW(key, L"NoModify", 0, REG_DWORD, (BYTE *)&one, sizeof one);
    RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, (BYTE *)&one, sizeof one);
    RegSetValueExW(key, L"EstimatedSize", 0, REG_DWORD, (BYTE *)&size, sizeof size);
    RegCloseKey(key);
}

/* ── The uninstaller ────────────────────────────────────────────────────── */

static int uninstall(const wchar_t *dest)
{
    /* What the installer puts there, and the logs. saves\ and mods.ini stay. */
    static const wchar_t *const folders[] = { L"game", L"mods", L"licenses" };
    static const wchar_t *const files[] = { L"SDL2.dll", L"SDL3.dll", L"icon.svg",
        L"tetrisworlds.log", L"xbox_kernel.log", UNINSTALL, MARKER };
    wchar_t path[LONGPATH], text[LONGPATH + 200], where[LONGPATH];
    DWORD size = sizeof where;

    swprintf(path, LONGPATH, L"%ls\\" MARKER, dest);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return 1;                           /* not the game's folder */
    swprintf(text, LONGPATH + 200, L"Remove Tetris Worlds from this folder?\n\n%ls\n\n"
             L"Your saves and settings stay there.", dest);
    if (MessageBoxW(NULL, text, NAME, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return 0;
    swprintf(path, LONGPATH, L"%ls\\" PROGRAM, dest);
    if (!DeleteFileW(path) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        MessageBoxW(NULL, L"Tetris Worlds is running. Close it, then try again.", NAME, MB_OK | MB_ICONERROR);
        return 1;
    }
    for (int i = 0; i < 3; i++) {
        swprintf(path, LONGPATH, L"%ls\\%ls", dest, folders[i]);
        remove_tree(path);
    }
    for (int i = 0; i < (int)(sizeof files / sizeof *files); i++) {
        swprintf(path, LONGPATH, L"%ls\\%ls", dest, files[i]);
        DeleteFileW(path);
    }
    if (shortcut_path(CSIDL_PROGRAMS, path) && shortcut_is_for(path, dest))
        DeleteFileW(path);
    if (shortcut_path(CSIDL_DESKTOPDIRECTORY, path) && shortcut_is_for(path, dest))
        DeleteFileW(path);
    if (!RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"InstallLocation", RRF_RT_REG_SZ, NULL, where, &size)
        && !_wcsicmp(where, dest))
        RegDeleteKeyW(HKEY_CURRENT_USER, REG_KEY);
    RemoveDirectoryW(dest);                 /* if nothing is left in it */
    MessageBoxW(NULL, L"Tetris Worlds has been removed.", NAME, MB_OK | MB_ICONINFORMATION);
    return 0;
}

/* A program cannot delete itself, so a copy in the temporary folder does it. */
static int start_uninstaller(int argc, wchar_t **argv)
{
    wchar_t self[LONGPATH], copy[MAX_PATH], temp[MAX_PATH], command[LONGPATH * 2], marker[LONGPATH];
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;

    if (argc == 4 && !wcscmp(argv[1], L"/remove")) {
        HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(argv[2], NULL, 10));
        int code;
        if (parent) {
            WaitForSingleObject(parent, 10000);
            CloseHandle(parent);
        }
        code = uninstall(argv[3]);
        GetModuleFileNameW(NULL, self, LONGPATH);
        MoveFileExW(self, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);   /* only an administrator may */
        return code;
    }
    GetModuleFileNameW(NULL, self, LONGPATH);
    GetTempPathW(MAX_PATH, temp);
    swprintf(copy, MAX_PATH, L"%lstetrisworlds-uninstall.exe", temp);
    PathRemoveFileSpecW(self);
    swprintf(marker, LONGPATH, L"%ls\\" MARKER, self);
    if (GetFileAttributesW(marker) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL, L"This installer is damaged or incomplete. Download it again.", TITLE,
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    GetModuleFileNameW(NULL, command, LONGPATH);
    if (!CopyFileW(command, copy, FALSE)) {
        MessageBoxW(NULL, L"The temporary folder cannot be written to.", NAME, MB_OK | MB_ICONERROR);
        return 1;
    }
    swprintf(command, LONGPATH, L"\"%ls\" /remove %lu", copy, GetCurrentProcessId());
    add_argument(command, self);
    if (CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, temp, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}

/* ── The window ─────────────────────────────────────────────────────────── */

enum { W = 560, H = 470, M = 24 };          /* its size and margin at 96 dpi */

static HWND control(const wchar_t *class, const wchar_t *text, DWORD style, int id)
{
    HWND h = CreateWindowExW(0, class, text, WS_CHILD | style, 0, 0, 0, 0, g_win,
                             (HMENU)(INT_PTR)id, g_inst, NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, 0);
    return h;
}

static void make_fonts(void)
{
    NONCLIENTMETRICSW m = { .cbSize = sizeof m };
    LOGFONTW f;

    if (g_font) {
        DeleteObject(g_font);
        DeleteObject(g_bold);
        DeleteObject(g_large);
    }
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0);
    f = m.lfMessageFont;
    f.lfWidth = 0;
    f.lfHeight = -px(12);
    g_font = CreateFontIndirectW(&f);
    f.lfWeight = FW_SEMIBOLD;
    g_bold = CreateFontIndirectW(&f);
    f.lfHeight = -px(20);
    g_large = CreateFontIndirectW(&f);
}

static void place(HWND h, int x, int y, int w, int height, int visible)
{
    MoveWindow(h, px(x), px(y), px(w), px(height), TRUE);
    ShowWindow(h, visible ? SW_SHOW : SW_HIDE);
}

enum { FIRST_IS_PATH = 1, SECOND_IS_PATH = 2 };

/* Two lines of text. Text wraps; a path has no spaces to wrap at, so it is
 * shortened in the middle to fit. */
static void set_lines(HWND h, const wchar_t *first, const wchar_t *second, int paths)
{
    static wchar_t text[LONGPATH * 2];
    const wchar_t *lines[2] = { first, second };
    wchar_t shown[MAX_PATH];
    HDC dc = GetDC(h);
    HGDIOBJ old = SelectObject(dc, g_font);

    text[0] = 0;
    for (int i = 0; i < 2; i++) {
        if (i)
            wcscat(text, L"\n");
        if (paths & (1 << i)) {
            swprintf(shown, MAX_PATH, L"%.*ls", MAX_PATH - 1, lines[i]);
            PathCompactPathW(dc, shown, px(W - 2 * M));
            wcscat(text, shown);
        } else
            wcscat(text, lines[i]);
    }
    SelectObject(dc, old);
    ReleaseDC(h, dc);
    SetWindowTextW(h, text);
}

/* Puts every control where the page at hand has it. */
static void lay_out(void)
{
    int setup = g_page == SETUP, busy = g_page == INSTALLING, end = !setup && !busy;
    HWND all[] = { g_source, g_image, g_folder, g_dest, g_change, g_menu, g_desktop, g_detail,
                   g_main, g_second };

    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        SendMessageW(all[i], WM_SETFONT, (WPARAM)g_font, TRUE);
    SendMessageW(g_heading, WM_SETFONT, (WPARAM)g_large, TRUE);
    SendMessageW(g_source_title, WM_SETFONT, (WPARAM)g_bold, TRUE);
    SendMessageW(g_dest_title, WM_SETFONT, (WPARAM)g_bold, TRUE);
    place(g_heading, M, 20, W - 2 * M, 30, 1);
    place(g_source_title, M, 66, W - 2 * M, 20, setup);
    place(g_source, M, 88, W - 2 * M, 72, setup);
    place(g_image, M, 164, 120, 28, setup);
    place(g_folder, M + 128, 164, 120, 28, setup);
    place(g_dest_title, M, 214, W - 2 * M, 20, setup);
    place(g_dest, M, 236, W - 2 * M, 54, setup);
    place(g_change, M, 294, 120, 28, setup);
    place(g_menu, M, 340, W - 2 * M, 22, setup);
    place(g_desktop, M, 364, W - 2 * M, 22, setup);
    for (int i = 0; i < g_step_count; i++) {
        SendMessageW(g_steps[i], WM_SETFONT, (WPARAM)(i == g_step ? g_bold : g_font), TRUE);
        place(g_steps[i], M, 70 + 30 * i, W - 2 * M, 22, busy);
    }
    place(g_bar, M, 270, W - 2 * M, 18, busy);
    place(g_detail, M, end ? 70 : 296, W - 2 * M, end ? 250 : 80, !setup);
    place(g_main, W - M - 120, H - M - 32, 120, 32, !busy);
    place(g_second, busy ? W - M - 120 : W - M - 248, H - M - 32, 120, 32,
          busy || g_page == DONE || (g_page == FAILED && g_log_helps));
    InvalidateRect(g_win, NULL, TRUE);
}

static void show(int page)
{
    static const wchar_t *const main_text[] = { L"Install", L"", L"Play", L"Back" };
    static const wchar_t *const second_text[] = { L"", L"Cancel", L"Close", L"Show Log" };

    g_page = page;
    SetWindowTextW(g_heading, page == SETUP ? L"Install Tetris Worlds"
                   : page == INSTALLING ? (g_updating ? L"Updating" : L"Installing")
                   : page == DONE ? L"Tetris Worlds is ready" : L"That did not work");
    SetWindowTextW(g_main, page == SETUP && g_updating ? L"Update" : main_text[page]);
    SetWindowTextW(g_second, second_text[page]);
    EnableWindow(g_second, TRUE);
    EnableWindow(g_main, page != SETUP || (g_source_ok && g_dest_ok));
    lay_out();
    SetFocus(page == INSTALLING ? g_second : page == SETUP && !g_source_ok ? g_image : g_main);
}

static void refresh_setup(void)
{
    SetWindowTextW(g_main, g_updating ? L"Update" : L"Install");
    EnableWindow(g_main, g_source_ok && g_dest_ok);
    EnableWindow(g_image, g_ready);
    EnableWindow(g_folder, g_ready);
    EnableWindow(g_change, g_ready);
    InvalidateRect(g_source, NULL, TRUE);
    InvalidateRect(g_dest, NULL, TRUE);
    if (g_source_ok && g_dest_ok && (GetFocus() == g_image || GetFocus() == g_folder))
        SetFocus(g_main);                   /* all chosen: Enter goes on */
}

static void set_source(const wchar_t *path)
{
    g_source_ok = g_source_error = 0;
    wcsncpy(g_source_path, path, LONGPATH - 1);
    set_lines(g_source, L"Checking…", path, SECOND_IS_PATH);
    refresh_setup();
    ask(CHECK, L"check", path, NULL);
}

static void set_dest(const wchar_t *path)
{
    g_dest_ok = g_dest_error = g_updating = 0;
    if (path != g_dest_path)
        wcsncpy(g_dest_path, path, LONGPATH - 1);
    set_lines(g_dest, g_dest_path, L"", FIRST_IS_PATH);
    refresh_setup();
    if (g_ready)
        ask(WHERE, L"where", g_dest_path, NULL);
}

/* Windows' own dialog for a file or a folder */
static void choose(int folder, const wchar_t *title, void (*chosen)(const wchar_t *))
{
    static const COMDLG_FILTERSPEC types[] = {
        { L"Disc images (*.iso, *.xiso)", L"*.iso;*.xiso" }, { L"All files", L"*.*" } };
    IFileOpenDialog *d;
    IShellItem *item;
    DWORD options;
    wchar_t *path;

    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileOpenDialog, (void **)&d)))
        return;
    IFileOpenDialog_GetOptions(d, &options);
    IFileOpenDialog_SetOptions(d, options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : 0));
    IFileOpenDialog_SetTitle(d, title);
    if (!folder)
        IFileOpenDialog_SetFileTypes(d, 2, types);
    if (SUCCEEDED(IFileOpenDialog_Show(d, g_win)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &item))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
            chosen(path);
            CoTaskMemFree(path);
        }
        IShellItem_Release(item);
    }
    IFileOpenDialog_Release(d);
}

static void show_step(void)
{
    for (int i = 0; i < g_step_count; i++) {
        wchar_t text[100];
        swprintf(text, 100, i < g_step ? L"%ls: done" : L"%ls", g_step_names[i]);
        SetWindowTextW(g_steps[i], text);
        SendMessageW(g_steps[i], WM_SETFONT, (WPARAM)(i == g_step ? g_bold : g_font), TRUE);
    }
}

static void start_install(void)
{
    g_step = 0;
    g_cancelling = 0;
    g_result[0] = 0;
    SendMessageW(g_bar, PBM_SETPOS, 0, 0);
    SetWindowTextW(g_detail, L"");
    show(INSTALLING);
    g_install = ask(INSTALL, L"install", g_source_path, g_dest_path);
}

static void cancel_install(void)
{
    DWORD put;

    if (!g_install || g_cancelling)
        return;
    g_cancelling = 1;
    EnableWindow(g_second, FALSE);
    SetWindowTextW(g_second, L"Cancelling…");
    WriteFile(g_install->in, "cancel\n", 7, &put, NULL);
}

static void failed(const wchar_t *text, int log_helps)
{
    g_log_helps = log_helps;
    SetWindowTextW(g_detail, text);
    show(FAILED);
}

static void got_line(Task *task, wchar_t *line)
{
    wchar_t kind = line[0], *rest = line[0] && line[1] ? line + 2 : line + wcslen(line);
    wchar_t text[LONGPATH + 200];

    if (!kind || (line[1] && line[1] != L' ') || task->number != g_checks[task->kind])
        return;                             /* not an answer, or to an older question */
    if (kind == L'D' || kind == L'U' || kind == L'E' || kind == L'C')
        task->answered = 1;
    if (task->kind == CHECK) {
        g_source_ok = kind == L'D';
        g_source_error = !g_source_ok;
        if (g_source_ok)
            set_lines(g_source, L"Tetris Worlds found", g_source_path, SECOND_IS_PATH);
        else
            set_lines(g_source, PathFindFileNameW(g_source_path), rest + 2, FIRST_IS_PATH);
        refresh_setup();
    } else if (task->kind == WHERE) {
        g_dest_ok = kind != L'E';
        g_dest_error = !g_dest_ok;
        g_updating = kind == L'U';
        set_lines(g_dest, g_dest_ok ? rest : g_dest_path, !g_dest_ok ? rest + 2 : g_updating
                  ? L"Already installed here. It will be updated; saves and settings are kept."
                  : L"Takes about 600 MB, and 500 MB more while installing.", FIRST_IS_PATH);
        refresh_setup();
    } else if (kind == L'N') {
        if (g_step_count < MAXSTEPS) {
            int known = 0;                  /* a second install names them again */
            for (int i = 0; i < g_step_count; i++)
                known |= !wcscmp(g_step_names[i], rest);
            if (!known) {
                wcsncpy(g_step_names[g_step_count], rest, 79);
                g_steps[g_step_count++] = control(L"STATIC", L"", SS_NOPREFIX, 0);
                show_step();
                lay_out();
            }
        }
    } else if (kind == L'P') {
        wchar_t *end;
        int step = (int)wcstol(rest, &end, 10);
        double part = wcstod(end, &end);
        if (step != g_step) {
            g_step = step;
            show_step();
        }
        SendMessageW(g_bar, PBM_SETPOS, (WPARAM)(part * 1000), 0);
        SetWindowTextW(g_detail, *end ? end + 1 : L"");
    } else if (kind == L'D') {
        wcsncpy(g_result, rest, LONGPATH - 1);
        add_to_windows(g_result);
        if (SendMessageW(g_menu, BM_GETCHECK, 0, 0) == BST_CHECKED)
            make_shortcut(CSIDL_PROGRAMS, g_result);
        if (SendMessageW(g_desktop, BM_GETCHECK, 0, 0) == BST_CHECKED)
            make_shortcut(CSIDL_DESKTOPDIRECTORY, g_result);
        swprintf(text, LONGPATH + 200, L"Installed in %ls.\n\nTo remove it, use Windows’ Settings, "
                 L"under Apps.", g_result);
        SetWindowTextW(g_detail, text);
        show(DONE);
    } else if (kind == L'E') {
        failed(rest + 2, rest[0] == L'1');
    } else if (kind == L'C') {
        show(SETUP);
        set_dest(g_dest_path);
    }
}

static void ended(Task *task)
{
    if (!task->answered && task->number == g_checks[task->kind]) {
        const wchar_t *text = L"The installer’s own files do not run. Security software may have "
                              L"blocked them; if so, allow this installer and try again.";
        if (task->kind == INSTALL)
            failed(text, 1);
        else {
            if (task->kind == CHECK)
                g_source_error = 1;
            else
                g_dest_error = 1;
            SetWindowTextW(task->kind == CHECK ? g_source : g_dest, text);
            refresh_setup();
        }
    }
    CloseHandle(task->in);
    if (task == g_install)
        g_install = NULL;
    free(task);
    if (g_closing && !g_install)
        DestroyWindow(g_win);
}

static void show_log(void)
{
    wchar_t path[MAX_PATH + 64];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, path))) {
        wcscat(path, L"\\tetrisworlds-installer\\install.log");
        ShellExecuteW(g_win, L"open", L"notepad.exe", path, NULL, SW_SHOWNORMAL);
    }
}

static void play(void)
{
    wchar_t path[LONGPATH];
    swprintf(path, LONGPATH, L"%ls\\" PROGRAM, g_result);
    if ((INT_PTR)ShellExecuteW(g_win, L"open", path, NULL, g_result, SW_SHOWNORMAL) <= 32)
        complain(L"The game did not start.");
    else
        DestroyWindow(g_win);
}

static void clicked(int id)
{
    switch (id) {
    case ID_IMAGE:  choose(0, L"Choose Your Disc Image", set_source); break;
    case ID_FOLDER: choose(1, L"Choose the Folder with the Game’s Files", set_source); break;
    case ID_DEST:   choose(1, L"Choose Where to Install", set_dest); break;
    case ID_MAIN:
        if (!IsWindowEnabled(g_main))
            break;
        if (g_page == SETUP)
            start_install();
        else if (g_page == DONE)
            play();
        else if (g_page == FAILED) {
            show(SETUP);
            set_dest(g_dest_path);
        }
        break;
    case ID_SECOND:
        if (g_page == INSTALLING)
            cancel_install();
        else if (g_page == DONE)
            DestroyWindow(g_win);
        else if (g_page == FAILED)
            show_log();
        break;
    }
}

static void resize_window(const RECT *at)
{
    RECT r = { 0, 0, px(W), px(H) };
    DWORD style = (DWORD)GetWindowLongW(g_win, GWL_STYLE);

    if (p_AdjustForDpi)
        p_AdjustForDpi(&r, style, FALSE, 0, g_dpi);
    else
        AdjustWindowRect(&r, style, FALSE);
    SetWindowPos(g_win, NULL, at ? at->left : 0, at ? at->top : 0, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | (at ? 0 : SWP_NOMOVE));
}

static LRESULT CALLBACK window_proc(HWND h, UINT message, WPARAM w, LPARAM l)
{
    switch (message) {
    case WM_READY:
        if (!w) {
            complain(L"The installer could not unpack itself. The download may be damaged, the disk "
                     L"full, or security software in the way.");
            DestroyWindow(h);
            return 0;
        }
        g_ready = 1;
        SetWindowTextW(g_source, L"Choose a disc image (.iso) of the original Xbox game, the “Online "
                       L"Enabled” version, or a folder with its files. You can also drop it here.");
        refresh_setup();
        SetFocus(g_image);
        set_dest(g_dest_path);
        if (g_source_path[0])
            set_source(g_source_path);
        return 0;
    case WM_LINE:
        got_line((Task *)w, (wchar_t *)l);
        free((void *)l);
        return 0;
    case WM_ENDED:
        ended((Task *)w);
        return 0;
    case WM_COMMAND:
        if (HIWORD(w) == BN_CLICKED) {
            int id = LOWORD(w), at = GetDlgCtrlID(GetFocus());
            if (id == IDOK)                     /* the Enter key: the button it is on */
                id = at == ID_MENU || at == ID_DESKTOP || !at ? ID_MAIN : at;
            clicked(id);
        }
        return 0;
    case WM_DROPFILES: {
        wchar_t path[LONGPATH];
        if (g_page == SETUP && DragQueryFileW((HDROP)w, 0, path, LONGPATH)) {
            if (g_ready)
                set_source(path);
            else                                /* once it is unpacked */
                wcsncpy(g_source_path, path, LONGPATH - 1);
        }
        DragFinish((HDROP)w);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HWND c = (HWND)l;
        COLORREF color = GetSysColor(COLOR_WINDOWTEXT);
        if ((c == g_source && g_source_error) || (c == g_dest && g_dest_error))
            color = RGB(196, 43, 28);
        else if (c == g_source && g_source_ok)
            color = RGB(15, 123, 15);
        for (int i = 0; i < g_step_count; i++)
            if (c == g_steps[i] && i != g_step)
                color = i < g_step ? RGB(15, 123, 15) : GetSysColor(COLOR_GRAYTEXT);
        SetBkMode((HDC)w, TRANSPARENT);
        SetTextColor((HDC)w, color);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case 0x02E0:                                /* WM_DPICHANGED */
        g_dpi = HIWORD(w);
        make_fonts();
        resize_window((RECT *)l);
        lay_out();
        return 0;
    case WM_CLOSE:
        if (g_install) {
            if (g_closing || MessageBoxW(h, g_updating ? L"Stop updating? The game stays as it was before."
                    : L"Stop installing? Nothing will be left behind in the folder you chose.", TITLE,
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return 0;
            if (g_install) {                    /* it may have ended meanwhile */
                g_closing = 1;
                cancel_install();
                return 0;
            }
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, message, w, l);
}

static void make_window(void)
{
    WNDCLASSW c = { .lpfnWndProc = window_proc, .hInstance = g_inst, .lpszClassName = L"TetrisWorldsSetup",
                    .hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(1)), .hCursor = LoadCursorW(NULL, IDC_ARROW),
                    .hbrBackground = GetSysColorBrush(COLOR_WINDOW) };
    HMODULE user = GetModuleHandleW(L"user32.dll");
    UINT (WINAPI *dpi_of)(HWND) = (void *)GetProcAddress(user, "GetDpiForWindow");
    wchar_t home[MAX_PATH];

    p_AdjustForDpi = (void *)GetProcAddress(user, "AdjustWindowRectExForDpi");
    RegisterClassW(&c);
    g_win = CreateWindowExW(0, c.lpszClassName, TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX
                            | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, W, H, NULL, NULL, g_inst, NULL);
    if (dpi_of)
        g_dpi = dpi_of(g_win);
    make_fonts();
    g_heading = control(L"STATIC", L"", SS_NOPREFIX, 0);
    g_source_title = control(L"STATIC", L"Your copy of Tetris Worlds", SS_NOPREFIX, 0);
    g_source = control(L"STATIC", L"Getting ready…", SS_NOPREFIX, 0);
    g_image = control(L"BUTTON", L"&Disc Image…", WS_TABSTOP, ID_IMAGE);
    g_folder = control(L"BUTTON", L"&Folder…", WS_TABSTOP, ID_FOLDER);
    g_dest_title = control(L"STATIC", L"Install to", SS_NOPREFIX, 0);
    g_dest = control(L"STATIC", L"", SS_NOPREFIX, 0);
    g_change = control(L"BUTTON", L"&Change…", WS_TABSTOP, ID_DEST);
    g_menu = control(L"BUTTON", L"Add to the &Start menu", WS_TABSTOP | BS_AUTOCHECKBOX, ID_MENU);
    g_desktop = control(L"BUTTON", L"Add a shortcut to the des&ktop", WS_TABSTOP | BS_AUTOCHECKBOX, ID_DESKTOP);
    g_bar = control(PROGRESS_CLASSW, L"", PBS_SMOOTH, 0);
    g_detail = control(L"STATIC", L"", SS_NOPREFIX, 0);
    g_second = control(L"BUTTON", L"", WS_TABSTOP, ID_SECOND);
    g_main = control(L"BUTTON", L"Install", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_MAIN);
    SendMessageW(g_bar, PBM_SETRANGE32, 0, 1000);
    SendMessageW(g_menu, BM_SETCHECK, BST_CHECKED, 0);
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, home)))
        swprintf(g_dest_path, LONGPATH, L"%ls\\Games\\" NAME, home);
    resize_window(NULL);
    refresh_setup();
    set_lines(g_dest, g_dest_path, L"", FIRST_IS_PATH);
    show(SETUP);
    DragAcceptFiles(g_win, TRUE);
    ShowWindow(g_win, SW_SHOWNORMAL);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, wchar_t *line, int how)
{
    INITCOMMONCONTROLSEX controls = { sizeof controls, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS };
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
    wchar_t temp[MAX_PATH], **argv;
    HANDLE self = open_self();
    Trailer t;
    int argc, whole;
    MSG m;

    (void)prev; (void)line; (void)how;
    g_inst = inst;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControlsEx(&controls);
    whole = read_trailer(self, &t);
    CloseHandle(self);
    if (!whole)
        return start_uninstaller(argc, argv);

    /* What is started here ends with this program, however that ends. */
    g_job = CreateJobObjectW(NULL, NULL);
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    GetTempPathW(MAX_PATH, temp);
    swprintf(g_temp, MAX_PATH, L"%lstetrisworlds-installer-%lu", temp, GetCurrentProcessId());
    remove_tree(g_temp);
    if (!CreateDirectoryW(g_temp, NULL)) {
        complain(L"The temporary folder cannot be written to.");
        return 1;
    }
    if (argc > 1)                               /* dropped on the program's icon */
        wcsncpy(g_source_path, argv[1], LONGPATH - 1);
    make_window();
    CloseHandle((HANDLE)_beginthreadex(NULL, 0, unpack_thread, NULL, 0, NULL));
    while (GetMessageW(&m, NULL, 0, 0) > 0)
        if (!IsDialogMessageW(g_win, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    TerminateJobObject(g_job, 1);
    for (int i = 0; i < 20 && GetFileAttributesW(g_temp) != INVALID_FILE_ATTRIBUTES; i++) {
        remove_tree(g_temp);                    /* again if something still had a file open */
        if (GetFileAttributesW(g_temp) != INVALID_FILE_ATTRIBUTES)
            Sleep(100);
    }
    return 0;
}
