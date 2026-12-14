/*
 * cegcc_entry.c - minimal entry wrapper for the CeGCC-built nativeapp.
 *
 * The MSVC nativeapp uses wWinMainCRTStartup directly.  CeGCC's libmingw32
 * provides a mainCRTStartup that calls main(), so this wrapper forwards to
 * the app's wWinMain.
 */

#include <windows.h>

extern int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                           LPWSTR lpCmdLine, int nShowCmd);

int main(void)
{
    return wWinMain(GetModuleHandleW(NULL), NULL, GetCommandLineW(), 1);
}
