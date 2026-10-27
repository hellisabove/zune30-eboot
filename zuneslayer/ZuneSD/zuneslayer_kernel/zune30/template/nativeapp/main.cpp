/*
 * Zune 30 NOR Flash Sector 0 (EBoot) Patcher & Dumper
 * Uses standalone modular driver: nor_flash.h
 */

#include <windows.h>
#include "nor_flash.h"

#define DUMP_ONLY           1            // Set to 1 for safe read-only dump; set to 0 to flash
#define SECTOR_0_SIZE       NOR_SECTOR_SIZE_256KB
#define PAYLOAD_PATH        L"\\gametitle\\584E07D1\\Content\\EBoot-patched-flat.bin"
#define DUMP_PATH_GAME      L"\\gametitle\\584E07D1\\Content\\EBoot-dump.bin"
#define DUMP_PATH_DOCS      L"\\My Documents\\EBoot-dump.bin"

// Function pointer types for dynamically resolving CE kernel APIs
typedef BOOL (WINAPI *pfnVirtualCopy)(LPVOID, LPVOID, DWORD, DWORD);
typedef BOOL (WINAPI *pfnSetKMode)(BOOL);

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    HMODULE hCore = GetModuleHandle(L"coredll.dll");
    if (!hCore) return 1;

    pfnSetKMode fnSetKMode = (pfnSetKMode)GetProcAddress(hCore, L"SetKMode");
    pfnVirtualCopy fnVirtualCopy = (pfnVirtualCopy)GetProcAddress(hCore, L"VirtualCopy");

    if (fnSetKMode) fnSetKMode(TRUE);

    // 1. Map physical NOR Flash address 0xA0000000 (256 KB)
    volatile uint16_t* pNor = (volatile uint16_t*)VirtualAlloc(NULL, SECTOR_0_SIZE, MEM_RESERVE, PAGE_NOACCESS);
    if (!pNor || !fnVirtualCopy((LPVOID)pNor, (LPVOID)(IMX31_PHYSICAL_NOR_BASE >> 8), SECTOR_0_SIZE, PAGE_READWRITE | PAGE_NOCACHE | PAGE_PHYSICAL)) {
        MessageBox(NULL, L"VirtualCopy physical NOR Flash mapping failed!", L"Zune NOR Tool", MB_ICONERROR | MB_OK);
        return 2;
    }

    // 2. Dump live NOR Sector 0 to file
    HANDLE hDump = CreateFile(DUMP_PATH_GAME, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (hDump == INVALID_HANDLE_VALUE) {
        hDump = CreateFile(DUMP_PATH_DOCS, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    }

    if (hDump != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hDump, (LPCVOID)pNor, SECTOR_0_SIZE, &written, NULL);
        CloseHandle(hDump);
    } else {
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        MessageBox(NULL, L"Failed to create dump file on storage!", L"Zune NOR Tool", MB_ICONERROR | MB_OK);
        return 3;
    }

#if DUMP_ONLY
    // Safe Read-Only Mode: Exit immediately after dump
    VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
    MessageBox(NULL, 
        L"SUCCESS: NOR Sector 0 dumped!\nSaved to Content\\EBoot-dump.bin\n(262,144 bytes, 100% read-only, zero writes performed)", 
        L"Zune NOR Dumper", 
        MB_ICONINFORMATION | MB_OK);
    return 0;
#else
    // Flashing mode
    HANDLE hFile = CreateFile(PAYLOAD_PATH, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        MessageBox(NULL, L"Failed to open EBoot-patched-flat.bin from Content directory!", L"Zune NOR Flasher", MB_ICONERROR | MB_OK);
        return 4;
    }

    BYTE* pPayload = (BYTE*)LocalAlloc(LMEM_FIXED, SECTOR_0_SIZE);
    if (!pPayload) {
        CloseHandle(hFile);
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        return 5;
    }

    DWORD bytesRead = 0;
    ReadFile(hFile, pPayload, SECTOR_0_SIZE, &bytesRead, NULL);
    CloseHandle(hFile);

    if (bytesRead != SECTOR_0_SIZE) {
        LocalFree(pPayload);
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        MessageBox(NULL, L"EBoot-patched-flat.bin size is invalid!", L"Zune NOR Flasher", MB_ICONERROR | MB_OK);
        return 6;
    }

    // Erase Sector 0 using standalone driver
    if (!nor_flash_erase_sector(pNor, 0, SECTOR_0_SIZE)) {
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        LocalFree(pPayload);
        MessageBox(NULL, L"CRITICAL ERROR: Failed to erase NOR Flash Sector 0!", L"Zune NOR Flasher", MB_ICONERROR | MB_OK);
        return 7;
    }

    // Program Sector 0 using standalone driver
    if (!nor_flash_program_buffer(pNor, 0, pPayload, SECTOR_0_SIZE)) {
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        LocalFree(pPayload);
        MessageBox(NULL, L"CRITICAL ERROR: Failed to program EBoot to NOR Flash!", L"Zune NOR Flasher", MB_ICONERROR | MB_OK);
        return 8;
    }

    // Verify Sector 0 using standalone driver
    if (!nor_flash_verify_buffer(pNor, 0, pPayload, SECTOR_0_SIZE)) {
        VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
        LocalFree(pPayload);
        MessageBox(NULL, L"CRITICAL ERROR: Flash readback verification failed!", L"Zune NOR Flasher", MB_ICONERROR | MB_OK);
        return 9;
    }

    VirtualFree((LPVOID)pNor, 0, MEM_RELEASE);
    LocalFree(pPayload);

    MessageBox(NULL, 
        L"SUCCESS: EBoot patched and verified!\nNOR Flash Sector 0 updated.\nDevice will now boot unsigned nk.bin & recovery.bin.\nPlease reboot.", 
        L"Zune NOR Flasher", 
        MB_ICONINFORMATION | MB_OK);

    return 0;
#endif
}
