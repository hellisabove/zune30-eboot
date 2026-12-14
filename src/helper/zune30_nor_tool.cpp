/*
 * zune30_nor_tool.cpp - Windows CE helper app for the zuneslayer Zune 30
 * kernel exploit.
 *
 * Target: Zune 30 ("Keel", i.MX31, Windows CE 5.0-class OS, zuneslayer
 * v3.3).  The app is intended to be launched by the zuneslayer exploiter
 * after it has obtained kernel privileges, so SetKMode/VirtualCopy are
 * usable.  The upstream launcher lacks a CreateProcess call; this checkout
 * adds a best-effort one, so treat the launch path as unverified.
 *
 * It maps the NOR and IIM physical pages with VirtualCopy(), then:
 *
 *   1. dumps the live 256 KiB EBoot (and optionally the full 2 MiB NOR)
 *   2. dumps the i.MX31 IIM page (0x5001C000, 4 KiB) for fuse inspection
 *   3. optionally sends the dumps/log to a host over WiFi (ws2.dll)
 *   4. optionally erases/programs the patched EBoot into NOR sector 0
 *   5. reads the result back and verifies it
 *
 * NK image findings:
 *   - coredll.dll contains export-name strings for SetKMode, VirtualCopy,
 *     OutputDebugStringW, NKDbgPrintfW, CeLog*, and the EventLog APIs.
 *   - The ROM registry uses \Hard Disk2 as the main writable volume.
 *   - gemstone.exe is the Pyxis shell; a headless helper does not need it.
 *
 * Pyxis/custom shell note:
 *   This app is deliberately headless.  It does not call into the Pyxis UI
 *   or assume Explorer is running.  The only optional UI call is MessageBox,
 *   disabled by default, because a custom shell may not present standard
 *   dialogs.  Results go to a log file next to the app, or under
 *   \Hard Disk2 / \My Documents.
 *
 * Build:
 *   Use the zuneslayer nativeapp project (STANDARDSDK_500 (ARMV4I),
 *   /subsystem:windowsce,5.00, Unicode, coredll/corelibc).  The app is a
 *   plain Win32 CE process launched by CreateProcess; it does not need XNA
 *   or OpenZDK at runtime.
 *
 * IMPORTANT:
 *   - Keep DUMP_ONLY=1 until you have a full backup and a recovery path.
 *   - The app must run from SDRAM.  The native app already does; never place
 *     code, stack or heap in NOR.
 *   - Do not run this while any other thread is touching NOR.
 *   - The NOR payload is the raw flat XIP image (first word 0xEA0007FE),
 *     not a B000FF container.  Do not write a B000FF file at NOR offset 0.
 *   - If the live dump differs from the CAB image, do not flash a patch
 *     built for the CAB build.  Use src/tools/find_patch_sites.py on the live
 *     dump and update PATCH_OFF_BOOT/PATCH_OFF_UPDATE (or re-analyze).
 *   - The flash path refuses a payload that differs from the live EBoot
 *     outside the two patch sites, so a wrong-build image cannot be written.
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "nor_flash.h"
#include "wifi_exfil.h"

/* CE 5.0 headers usually define these; keep fallbacks for older SDKs. */
#ifndef PAGE_NOCACHE
#define PAGE_NOCACHE  0x00000200
#endif
#ifndef PAGE_PHYSICAL
#define PAGE_PHYSICAL 0x40000000
#endif
#ifndef MB_SETFOREGROUND
#define MB_SETFOREGROUND 0x00010000L
#endif
#ifndef MB_TOPMOST
#define MB_TOPMOST 0x00040000L
#endif

/* ------------------------------------------------------------------ */
/* Configuration                                                      */
/* ------------------------------------------------------------------ */

#define DUMP_ONLY           1
#define ALLOW_FLASH         0       /* set to 1 only after a verified backup */
#define DUMP_FULL_NOR       0       /* 1 = also write the full 2 MiB NOR */
#define USE_MESSAGEBOX      0       /* 1 = optional dialogs; NOT reliable on Zune 30 */
#define USE_NKDBG           0       /* 1 = also call NKDbgPrintfW (kernel debug channel) */
#define USE_DEBUG_TAP       1       /* mirror to debug output even when the file log works */

/* Optional WiFi exfiltration.  Join the Zune to the same network as the
 * host first, then set the host's dotted IPv4 address and run
 * src/tools/wifi_receive.py.  This is a fallback for MTP/file-retrieval
 * problems; it is not required for the read-only dump. */
#define USE_WIFI_EXFIL      0
#define WIFI_EXFIL_HOST     "192.168.1.100"
#define WIFI_EXFIL_PORT     5555

/* Patch offsets for the build being flashed.  Verify with
 * src/tools/find_patch_sites.py on the live dump first. */
#define PATCH_OFF_BOOT      0x249DC
#define PATCH_OFF_UPDATE    0x25264

#define NOR_PHYS            0xA0000000u
#define IIM_PHYS            0x5001C000u
#define IIM_SIZE            0x00001000u
#define NOR_SIZE            0x00200000u
#define EBOOT_SIZE          0x00040000u

#define CONTENT_DIR         L"\\gametitle\\584E07D1\\Content\\"
#define PATCHED_NAME        L"EBoot-patched-flat.bin"
#define EBOOT_DUMP_NAME     L"eboot-dump.bin"
#define NOR_DUMP_NAME       L"nor-dump.bin"
#define EBOOT_BACKUP_NAME   L"eboot-backup.bin"
#define IIM_DUMP_NAME       L"iim-dump.bin"
#define LOG_NAME            L"nor-tool.log"

typedef BOOL (WINAPI *pfnSetKMode)(BOOL);
typedef BOOL (WINAPI *pfnVirtualCopy)(LPVOID, LPVOID, DWORD, DWORD);
typedef int (WINAPI *pfnNKDbgPrintfW)(const wchar_t *fmt, ...);

static pfnSetKMode     g_SetKMode;
static pfnVirtualCopy  g_VirtualCopy;
static pfnNKDbgPrintfW g_NKDbgPrintfW;
static wchar_t         g_out_dir[MAX_PATH];
static wchar_t         g_log_path[MAX_PATH];
static uint32_t        g_nor_map_size;

/* ------------------------------------------------------------------ */
/* Logging                                                            */
/* ------------------------------------------------------------------ */

static void log_msg(const wchar_t *msg)
{
    HANDLE h;
    DWORD done;
    char ansi[1024];
    int n;
    bool file_ok = false;

    /* The file log is the real log.  OutputDebugStringW/NKDbgPrintfW are
     * only a debug tap: they are a no-op in retail without a debugger or
     * KITL, which is exactly why they are not the primary channel. */
    if (g_log_path[0] != 0) {
        h = CreateFileW(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL,
                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            n = WideCharToMultiByte(CP_ACP, 0, msg, -1, ansi, sizeof(ansi),
                                    NULL, NULL);
            if (n > 1)
                WriteFile(h, ansi, (DWORD)(n - 1), &done, NULL);
            WriteFile(h, "\r\n", 2, &done, NULL);
            CloseHandle(h);
            file_ok = true;
        }
    }

#if USE_DEBUG_TAP
    (void)file_ok;
    OutputDebugStringW(msg);
    OutputDebugStringW(L"\r\n");
#if USE_NKDBG
    if (g_NKDbgPrintfW)
        g_NKDbgPrintfW(L"%s\r\n", msg);
#endif
#else
    /* If the file could not be written, at least try the debug tap. */
    if (!file_ok) {
        OutputDebugStringW(msg);
        OutputDebugStringW(L"\r\n");
#if USE_NKDBG
        if (g_NKDbgPrintfW)
            g_NKDbgPrintfW(L"%s\r\n", msg);
#endif
    }
#endif
}

static void ui_msg(const wchar_t *msg)
{
    /* Always write the file log first.  MessageBox is only an optional
     * visual extra: the Zune 30 shell is a custom Pyxis/gemstone UI, so a
     * standard dialog is not guaranteed to appear or receive input focus.
     * It is also modal; if it is hidden behind the XNA game the app can
     * block forever.  Never make it the only record of a result. */
    log_msg(msg);
#if USE_MESSAGEBOX
    /* Ask GWES to put the dialog in front; the Zune shell may otherwise
     * keep its own full-screen window above it.  These flags are ignored
     * if the shell does not support them. */
    MessageBoxW(NULL, msg, L"Zune NOR Tool",
                MB_ICONINFORMATION | MB_OK | MB_SETFOREGROUND | MB_TOPMOST);
#endif
}

static void ui_err(const wchar_t *msg)
{
    /* Log before showing anything, so a hidden/blocking dialog cannot lose
     * the error.  Keep USE_MESSAGEBOX=0 for unattended runs. */
    log_msg(msg);
#if USE_MESSAGEBOX
    MessageBoxW(NULL, msg, L"Zune NOR Tool",
                MB_ICONERROR | MB_OK | MB_SETFOREGROUND | MB_TOPMOST);
#endif
}

/* Test whether a directory is writable, and remember it. */
static bool try_dir(const wchar_t *dir)
{
    wchar_t probe[MAX_PATH];
    HANDLE h;
    DWORD done;

    _snwprintf(probe, MAX_PATH, L"%s.zunetest", dir);
    h = CreateFileW(probe, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    WriteFile(h, "x", 1, &done, NULL);
    CloseHandle(h);
    DeleteFileW(probe);
    _snwprintf(g_out_dir, MAX_PATH, L"%s", dir);
    _snwprintf(g_log_path, MAX_PATH, L"%s%s", g_out_dir, LOG_NAME);
    return true;
}

/* Find a writable output directory.  Try the app's own directory first
 * (the XNA content directory), then the writable Zune volume. */
static bool choose_output_dir(void)
{
    static const wchar_t *dirs[] = {
        CONTENT_DIR,
        L"\\Hard Disk2\\Temp\\",
        L"\\Hard Disk2\\",
        L"\\My Documents\\",
        L"\\Temp\\",
        L"\\",
    };
    wchar_t app[MAX_PATH];
    wchar_t dir[MAX_PATH];
    unsigned i;

    if (GetModuleFileNameW(NULL, app, MAX_PATH)) {
        wchar_t *slash = wcsrchr(app, L'\\');
        if (slash) {
            *slash = 0;
            _snwprintf(dir, MAX_PATH, L"%s\\", app);
            if (try_dir(dir))
                return true;
        }
    }

    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (try_dir(dirs[i]))
            return true;
    }
    return false;
}

static void out_path(const wchar_t *name, wchar_t *dst, size_t dst_chars)
{
    _snwprintf(dst, dst_chars, L"%s%s", g_out_dir, name);
}

/* ------------------------------------------------------------------ */
/* File / mapping helpers                                             */
/* ------------------------------------------------------------------ */

static void *map_physical(uint32_t pa, uint32_t size, DWORD protect)
{
    void *va = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS);
    if (!va)
        return NULL;

    if (!g_VirtualCopy(va, (LPVOID)(pa >> 8), size,
                       protect | PAGE_NOCACHE | PAGE_PHYSICAL)) {
        VirtualFree(va, 0, MEM_RELEASE);
        return NULL;
    }
    return va;
}

static bool write_file(const wchar_t *path, const void *data, DWORD len)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD done = 0;
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return false;
    ok = WriteFile(h, data, len, &done, NULL);
    CloseHandle(h);
    return ok && done == len;
}

static bool read_file(const wchar_t *path, void *data, DWORD len)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD done = 0;
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE)
        return false;
    ok = ReadFile(h, data, len, &done, NULL);
    CloseHandle(h);
    return ok && done == len;
}

static uint32_t rd32(const volatile uint8_t *base, uint32_t off)
{
    return *(volatile uint32_t *)(base + off);
}

static bool read_payload(uint8_t *image)
{
    static const wchar_t *dirs[] = {
        CONTENT_DIR,
        L"\\Hard Disk2\\",
        L"\\My Documents\\",
        L"\\",
    };
    wchar_t path[MAX_PATH];
    unsigned i;

    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        _snwprintf(path, MAX_PATH, L"%s%s", dirs[i], PATCHED_NAME);
        if (read_file(path, image, EBOOT_SIZE))
            return true;
    }
    return false;
}

/* The two MinCrypt branches and the EBoot reset branch.  The offsets are
 * build-specific; see the provenance note at the top of this file. */
static bool verify_patched_image(const uint8_t *img, uint32_t len)
{
    if (len != EBOOT_SIZE)
        return false;
    if (*(const uint32_t *)(img + 0x00000) != 0xEA0007FEu)
        return false;                       /* external-boot branch */
    if (*(const uint32_t *)(img + PATCH_OFF_BOOT - 4) != 0xE3500000u)
        return false;                       /* cmp r0,#0 */
    if (*(const uint32_t *)(img + PATCH_OFF_BOOT) != 0xEA000001u)
        return false;                       /* boot signature bypass */
    if (*(const uint32_t *)(img + PATCH_OFF_UPDATE - 4) != 0xE3500000u)
        return false;
    if (*(const uint32_t *)(img + PATCH_OFF_UPDATE) != 0xEA000001u)
        return false;                       /* update signature bypass */
    return true;
}

/* The NOR-resident EBoot is a raw XIP image, not a B000FF container.  A
 * host-side patched image must be byte-identical to the live dump except
 * for the two MinCrypt branch words; otherwise it was built from a
 * different firmware and must not be flashed. */
static bool is_patch_byte(uint32_t off)
{
    return (off >= PATCH_OFF_BOOT && off < PATCH_OFF_BOOT + 4) ||
           (off >= PATCH_OFF_UPDATE && off < PATCH_OFF_UPDATE + 4);
}

static bool image_matches_live_except_patches(const uint8_t *img,
                                              const uint8_t *live,
                                              uint32_t len,
                                              uint32_t *first_diff)
{
    uint32_t i;
    for (i = 0; i < len; i++) {
        if (img[i] != live[i] && !is_patch_byte(i)) {
            if (first_diff)
                *first_diff = i;
            return false;
        }
    }
    return true;
}

static void dump_iim(void)
{
    wchar_t path[MAX_PATH];
    wchar_t msg[512];
    uint8_t *iim = (uint8_t *)map_physical(IIM_PHYS, IIM_SIZE,
                                           PAGE_READWRITE);
    if (!iim) {
        /* Non-fatal: log only, so an optional dialog cannot block the CFI
         * probe that follows. */
        log_msg(L"IIM VirtualCopy failed (continuing with NOR only).\r\n"
                L"If the kernel already maps AIPS2, the IIM may still be "
                L"readable at its static kernel VA.");
        return;
    }

    out_path(IIM_DUMP_NAME, path, MAX_PATH);
    if (!write_file(path, iim, IIM_SIZE))
        log_msg(L"Failed to write the IIM dump.");
    else {
        _snwprintf(msg, 512,
                 L"IIM dump written.\r\n"
                 L"IIM_PREV = 0x%08X\r\nIIM_SREV = 0x%08X\r\n"
                 L"bank0[0] = 0x%08X\r\nbank1[0] = 0x%08X\r\n\r\n"
                 L"Note: i.MX31 has no i.MX6-style SEC_CONFIG HAB close "
                 L"fuse. Use the live EBoot dump + check_hab.py for the "
                 L"HAB verdict.",
                 rd32(iim, 0x20), rd32(iim, 0x24),
                 rd32(iim, 0x800), rd32(iim, 0xC00));
        /* Log only.  A dialog here would block before the CFI probe and the
         * remaining register dumps.  The optional dialog is shown once, at
         * the end of the read-only run. */
        log_msg(msg);
    }

    VirtualFree(iim, 0, MEM_RELEASE);
}

static bool dump_block(const wchar_t *name, uint32_t pa, uint32_t size)
{
    wchar_t path[MAX_PATH];
    uint8_t *p = (uint8_t *)map_physical(pa, size, PAGE_READWRITE);
    bool ok;

    if (!p) {
        log_msg(L"register block VirtualCopy failed.");
        return false;
    }

    out_path(name, path, MAX_PATH);
    ok = write_file(path, p, size);
    VirtualFree(p, 0, MEM_RELEASE);
    return ok;
}

/* Read-only snapshot of the Tier-0 register blocks.  Compare on the host
 * with src/platform/zune30/startup-writes.csv and iomuxc.csv. */
static void dump_platform_regs(void)
{
    dump_block(L"regs-iomuxc.bin", 0x43FAC000u, 0x1000u);
    dump_block(L"regs-ccm.bin",    0x53F80000u, 0x1000u);
    dump_block(L"regs-gpio1.bin",  0x53FCC000u, 0x1000u);
    dump_block(L"regs-gpio2.bin",  0x53FD0000u, 0x1000u);
    dump_block(L"regs-gpio3.bin",  0x53FA4000u, 0x1000u);
    dump_block(L"regs-esdctl.bin", 0xB8001000u, 0x1000u);
    dump_block(L"regs-weim.bin",   0xB8002000u, 0x1000u);
    dump_block(L"regs-avic.bin",   0x68000000u, 0x1000u);
}

#if USE_WIFI_EXFIL
/* Frame types understood by src/tools/wifi_receive.py. */
#define WIFI_TYPE_LOG       1
#define WIFI_TYPE_EBOOT     2
#define WIFI_TYPE_NOR       3
#define WIFI_TYPE_IIM       4
#define WIFI_TYPE_REGS      5
#define WIFI_TYPE_OTHER     6

static void wifi_send_one(unsigned char type, const wchar_t *name,
                          const wchar_t *file)
{
    wchar_t path[MAX_PATH];
    char ansi[64];
    int n;

    out_path(file, path, MAX_PATH);
    n = WideCharToMultiByte(CP_ACP, 0, name, -1, ansi, sizeof(ansi),
                            NULL, NULL);
    if (n <= 1)
        return;
    if (!wifi_exfil_send_file(type, ansi, path)) {
        _snwprintf(path, MAX_PATH, L"WiFi exfil: failed to send %s",
                   name);
        log_msg(path);
    }
}

static void wifi_exfil_all(void)
{
    if (!wifi_exfil_begin(WIFI_EXFIL_HOST, WIFI_EXFIL_PORT)) {
        log_msg(L"WiFi exfil: connect failed. Check that the Zune is "
                L"associated, the host IP/port are correct, and the host "
                L"firewall allows the connection.");
        return;
    }

    log_msg(L"WiFi exfil: connected; sending dump files.");
    wifi_send_one(WIFI_TYPE_EBOOT, L"eboot-dump.bin", EBOOT_DUMP_NAME);
    wifi_send_one(WIFI_TYPE_IIM, L"iim-dump.bin", IIM_DUMP_NAME);
    wifi_send_one(WIFI_TYPE_REGS, L"regs-iomuxc.bin", L"regs-iomuxc.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-ccm.bin", L"regs-ccm.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-gpio1.bin", L"regs-gpio1.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-gpio2.bin", L"regs-gpio2.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-gpio3.bin", L"regs-gpio3.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-esdctl.bin", L"regs-esdctl.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-weim.bin", L"regs-weim.bin");
    wifi_send_one(WIFI_TYPE_REGS, L"regs-avic.bin", L"regs-avic.bin");
    if (DUMP_FULL_NOR)
        wifi_send_one(WIFI_TYPE_NOR, L"nor-dump.bin", NOR_DUMP_NAME);

    log_msg(L"WiFi exfil: dump files sent; sending log.");
    wifi_send_one(WIFI_TYPE_LOG, L"nor-tool.log", LOG_NAME);
    wifi_exfil_end();
    log_msg(L"WiFi exfil: done.");
}
#endif

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                    LPWSTR lpCmdLine, int nShowCmd)
{
    HMODULE coredll;
    uint8_t *nor = NULL;
    wchar_t path[MAX_PATH];
    wchar_t msg[512];
    nor_flash_t flash;
    nor_flash_t probe;
    unsigned int i;
    bool ok;

    (void)hInstance; (void)hPrevInstance; (void)lpCmdLine; (void)nShowCmd;

    if (!choose_output_dir()) {
        OutputDebugStringW(L"No writable output directory found.\r\n");
        return 1;
    }
    log_msg(L"Zune NOR tool starting.");

    coredll = GetModuleHandleW(L"coredll.dll");
    if (!coredll) {
        ui_err(L"coredll.dll not found.");
        return 2;
    }

    /* CE 5.0 exports these by name.  The exploiter has already put the
     * process in the kernel-privileged state. */
    g_SetKMode = (pfnSetKMode)GetProcAddress(coredll, L"SetKMode");
    g_VirtualCopy = (pfnVirtualCopy)GetProcAddress(coredll, L"VirtualCopy");
    g_NKDbgPrintfW = (pfnNKDbgPrintfW)GetProcAddress(coredll, L"NKDbgPrintfW");
    if (!g_VirtualCopy) {
        ui_err(L"VirtualCopy not exported by coredll.");
        return 3;
    }
    if (g_SetKMode)
        g_SetKMode(TRUE);
    log_msg(L"Kernel APIs resolved; SetKMode(TRUE) issued.");

    /* Prefer the full 2 MiB mapping; fall back to the 256 KiB EBoot
     * window if the kernel refuses a 2 MiB physical alias. */
    nor = (uint8_t *)map_physical(NOR_PHYS, NOR_SIZE, PAGE_READWRITE);
    g_nor_map_size = NOR_SIZE;
    if (!nor) {
        nor = (uint8_t *)map_physical(NOR_PHYS, EBOOT_SIZE, PAGE_READWRITE);
        g_nor_map_size = EBOOT_SIZE;
    }
    if (!nor) {
        ui_err(L"NOR VirtualCopy failed. Check that the process is really "
               L"kernel-privileged and that PAGE_PHYSICAL mapping is "
               L"allowed.");
        return 4;
    }
    _snwprintf(msg, 512, L"NOR mapped at %p (%u bytes).", nor,
             (unsigned)g_nor_map_size);
    log_msg(msg);

    /* 1. Always dump the live 256 KiB EBoot; optionally the full 2 MiB. */
    out_path(EBOOT_DUMP_NAME, path, MAX_PATH);
    if (!write_file(path, nor, EBOOT_SIZE)) {
        ui_err(L"EBoot dump failed (storage full or read-only).");
        VirtualFree(nor, 0, MEM_RELEASE);
        return 5;
    }
    log_msg(L"eboot-dump.bin written.");

    /* This is the direct answer to "is NOR really a flat EBoot?".  The
     * i.MX31 fetches from CS0 at reset; a B000FF container would start
     * with the ASCII bytes "B000FF\n", not an ARM branch. */
    {
        uint32_t w0 = rd32(nor, 0x00000);
        uint32_t wb = rd32(nor, PATCH_OFF_BOOT);
        uint32_t wu = rd32(nor, PATCH_OFF_UPDATE);
        _snwprintf(msg, 512,
                   L"live EBoot first word=0x%08X (%s); patch words "
                   L"0x%08X / 0x%08X",
                   w0,
                   (w0 == 0xEA0007FEu) ? L"raw XIP ARM branch" :
                   (w0 == 0x30303042u) ? L"B000FF container?" :
                                         L"unexpected",
                   wb, wu);
        log_msg(msg);
    }

    if (DUMP_FULL_NOR) {
        if (g_nor_map_size >= NOR_SIZE) {
            out_path(NOR_DUMP_NAME, path, MAX_PATH);
            if (!write_file(path, nor, NOR_SIZE))
                log_msg(L"Full NOR dump failed (storage full?)");
            else
                log_msg(L"nor-dump.bin written.");
        } else {
            log_msg(L"DUMP_FULL_NOR requested but only the 256 KiB window "
                    L"is mapped.");
        }
    }

    /* 2. Dump the IIM page and the Tier-0 register blocks. */
    dump_iim();
    dump_platform_regs();

    /* 3. Read-only CFI probe: validates the NOR driver and logs geometry.
     * This only issues CFI/autoselect commands and then resets; it does not
     * change array data. */
    memset(&probe, 0, sizeof(probe));
    nor_flash_attach(&probe, (uint32_t)(DWORD)nor);
    if (nor_flash_init(&probe)) {
        nor_flash_read_id(&probe);
        _snwprintf(msg, 512,
                   L"CFI OK: cmdset=%u size=0x%X regions=%u "
                   L"mfr=0x%04X dev=0x%04X",
                   (unsigned)probe.command_set, (unsigned)probe.total_size,
                   (unsigned)probe.region_count,
                   (unsigned)probe.manufacturer_id,
                   (unsigned)probe.device_id);
        log_msg(msg);
        for (i = 0; i < probe.region_count; i++) {
            _snwprintf(msg, 512,
                       L"  region %u: %u x 0x%X bytes",
                       i, (unsigned)probe.block_count[i],
                       (unsigned)probe.block_size[i]);
            log_msg(msg);
        }
    } else {
        log_msg(L"CFI init failed on the mapped NOR.");
    }

    if (DUMP_ONLY || !ALLOW_FLASH) {
#if USE_WIFI_EXFIL
        /* Best-effort: if WiFi is not associated or the socket is refused,
         * the files are still on disk.  Never let this block the run. */
        wifi_exfil_all();
#endif
        /* ui_msg logs first and only then (optionally) shows the single
         * end-of-run dialog, so a hidden/blocking MessageBox cannot lose
         * the result. */
        ui_msg(L"DUMP OK. Copy eboot-dump.bin, iim-dump.bin and the "
               L"regs-*.bin files off the device, then run "
               L"src/tools/check_hab.py --compare on eboot-dump.bin.");
        VirtualFree(nor, 0, MEM_RELEASE);
        return 0;
    }

    /* 3. Flashing path: validate the payload before touching NOR. */
    {
        uint8_t *image = (uint8_t *)LocalAlloc(LMEM_FIXED, EBOOT_SIZE);
        if (!image) {
            VirtualFree(nor, 0, MEM_RELEASE);
            return 6;
        }

        if (!read_payload(image)) {
            LocalFree(image);
            VirtualFree(nor, 0, MEM_RELEASE);
            ui_err(L"EBoot-patched-flat.bin not found or wrong size.");
            return 7;
        }

        if (!verify_patched_image(image, EBOOT_SIZE)) {
            LocalFree(image);
            VirtualFree(nor, 0, MEM_RELEASE);
            ui_err(L"Payload does not match the expected patched layout.\r\n"
                   L"Refusing to erase NOR.");
            return 8;
        }

        /* The payload must be this device's live EBoot with only the two
         * signature branches changed.  This is what makes the
         * dump-live / patch-on-host / flash-flat workflow safe. */
        {
            uint32_t diff = 0;
            if (!image_matches_live_except_patches(image, nor, EBOOT_SIZE,
                                                   &diff)) {
                _snwprintf(msg, 512,
                           L"Payload differs from live EBoot at 0x%X "
                           L"(outside the two patch sites).\r\n"
                           L"Refusing to flash a different firmware build.",
                           (unsigned)diff);
                LocalFree(image);
                VirtualFree(nor, 0, MEM_RELEASE);
                ui_err(msg);
                return 12;
            }
        }

        /* 4. Second backup immediately before erase. */
        out_path(EBOOT_BACKUP_NAME, path, MAX_PATH);
        if (!write_file(path, nor, EBOOT_SIZE)) {
            LocalFree(image);
            VirtualFree(nor, 0, MEM_RELEASE);
            ui_err(L"Pre-flash backup failed. Aborting.");
            return 9;
        }

        /* 5. Attach the driver to the VirtualCopy mapping. */
        memset(&flash, 0, sizeof(flash));
        nor_flash_attach(&flash, (uint32_t)(DWORD)nor);
        if (!nor_flash_init(&flash)) {
            LocalFree(image);
            VirtualFree(nor, 0, MEM_RELEASE);
            ui_err(L"CFI init failed on the mapped NOR.");
            return 10;
        }

        _snwprintf(msg, 512,
                 L"CFI OK: command set %u, %u bytes, %u regions.",
                 (unsigned)flash.command_set, (unsigned)flash.total_size,
                 (unsigned)flash.region_count);
        log_msg(msg);

        /* 6. Erase every CFI sector covering the 256 KiB EBoot region,
         * program it, and verify the whole range. */
        ok = nor_flash_erase_range(&flash, NOR_EBOOT_OFFSET, EBOOT_SIZE);
        if (ok)
            ok = nor_flash_program(&flash, NOR_EBOOT_OFFSET, image,
                                   EBOOT_SIZE);
        if (ok)
            ok = nor_flash_verify(&flash, NOR_EBOOT_OFFSET, image,
                                  EBOOT_SIZE);

        LocalFree(image);

        if (!ok) {
            VirtualFree(nor, 0, MEM_RELEASE);
            ui_err(L"FLASH FAILED. Do not reboot blindly.\r\n"
                   L"Use eboot-backup.bin/nor-dump.bin with a direct NOR "
                   L"programmer/clip to recover (JTAG only if SJC-verified).");
            return 11;
        }

        log_msg(L"FLASH OK: EBoot region erased, programmed and verified. "
                L"Reboot to run the patched EBoot.");
    }

    VirtualFree(nor, 0, MEM_RELEASE);
    return 0;
}
