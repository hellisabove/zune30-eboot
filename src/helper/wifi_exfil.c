/*
 * wifi_exfil.c - optional WiFi exfiltration for the Zune 30 NOR helper
 *
 * The Zune 30 has an 802.11b/g module and the OS image contains ws2.dll,
 * afd.dll, tcpstk.dll, dhcp.dll and ndisuio.dll.  This module uses the
 * standard Winsock 2 entry points from ws2.dll, loaded dynamically so the
 * nativeapp project does not need an extra import library.
 *
 * It is deliberately small and opt-in.  If WiFi is not associated, or the
 * network stack refuses a socket to this process, wifi_exfil_begin() fails
 * and the helper continues with its normal file log.
 *
 * The receiver is src/tools/wifi_receive.py.
 */

#include <windows.h>
#include <string.h>
#include <wchar.h>

#include "wifi_exfil.h"

#define WIFI_MAGIC0 'Z'
#define WIFI_MAGIC1 '3'
#define WIFI_MAGIC2 '0'
#define WIFI_MAGIC3 'W'

#define WIFI_AF_INET       2
#define WIFI_SOCK_STREAM   1
#define WIFI_IPPROTO_TCP   6
#define WIFI_INVALID_SOCK  ((UINT_PTR)~(UINT_PTR)0)

typedef struct {
    unsigned short wVersion;
    unsigned short wHighVersion;
    char szDescription[257];
    char szSystemStatus[129];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
} WIFI_WSADATA;

typedef struct {
    short sin_family;
    unsigned short sin_port;
    unsigned long sin_addr;
    char sin_zero[8];
} WIFI_SOCKADDR_IN;

typedef int (__stdcall *pfn_wsa_startup)(unsigned short, WIFI_WSADATA *);
typedef int (__stdcall *pfn_wsa_cleanup)(void);
typedef UINT_PTR (__stdcall *pfn_socket)(int, int, int);
typedef int (__stdcall *pfn_connect)(UINT_PTR, const void *, int);
typedef int (__stdcall *pfn_send)(UINT_PTR, const char *, int, int);
typedef int (__stdcall *pfn_closesocket)(UINT_PTR);

static HMODULE g_ws2;
static UINT_PTR g_sock = WIFI_INVALID_SOCK;
static int g_connected;
static int g_started;

static pfn_wsa_startup  g_WSAStartup;
static pfn_wsa_cleanup  g_WSACleanup;
static pfn_socket       g_socket;
static pfn_connect      g_connect;
static pfn_send         g_send;
static pfn_closesocket  g_closesocket;

/* Avoid a direct data-pointer-to-function-pointer cast warning. */
static int resolve(void *module, const wchar_t *name, void *out, size_t out_size)
{
    FARPROC proc;
    if (!module || !out || out_size != sizeof(proc))
        return 0;
    proc = GetProcAddress((HMODULE)module, name);
    if (!proc)
        return 0;
    memcpy(out, &proc, sizeof(proc));
    return 1;
}

static int load_ws2(void)
{
    g_ws2 = LoadLibraryW(L"ws2.dll");
    if (!g_ws2)
        return 0;

    if (!resolve(g_ws2, L"WSAStartup", &g_WSAStartup, sizeof(g_WSAStartup)) ||
        !resolve(g_ws2, L"WSACleanup", &g_WSACleanup, sizeof(g_WSACleanup)) ||
        !resolve(g_ws2, L"socket", &g_socket, sizeof(g_socket)) ||
        !resolve(g_ws2, L"connect", &g_connect, sizeof(g_connect)) ||
        !resolve(g_ws2, L"send", &g_send, sizeof(g_send)) ||
        !resolve(g_ws2, L"closesocket", &g_closesocket, sizeof(g_closesocket))) {
        FreeLibrary(g_ws2);
        g_ws2 = NULL;
        return 0;
    }
    return 1;
}

static unsigned long parse_ipv4(const char *s)
{
    unsigned int part[4];
    int n = 0;

    while (*s) {
        unsigned int v = 0;
        if (n >= 4 || *s < '0' || *s > '9')
            return 0xFFFFFFFFUL;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (unsigned int)(*s - '0');
            if (v > 255)
                return 0xFFFFFFFFUL;
            s++;
        }
        part[n++] = v;
        if (*s == '.')
            s++;
        else if (*s)
            return 0xFFFFFFFFUL;
    }
    if (n != 4)
        return 0xFFFFFFFFUL;

    /* in_addr is network order: bytes a.b.c.d in memory.  The target is
     * little-endian, so the integer value is a | b<<8 | c<<16 | d<<24. */
    return (unsigned long)(part[0] | (part[1] << 8) |
                           (part[2] << 16) | (part[3] << 24));
}

static unsigned short swap16(unsigned short v)
{
    return (unsigned short)((v >> 8) | (v << 8));
}

static int send_all(const void *buf, unsigned int len)
{
    const char *p = (const char *)buf;
    while (len) {
        int n = g_send(g_sock, p, (int)len, 0);
        if (n <= 0)
            return 0;
        p += n;
        len -= (unsigned int)n;
    }
    return 1;
}

static int send_header(unsigned char type, const char *name, unsigned int len)
{
    unsigned char hdr[10 + 255];
    unsigned int name_len = (unsigned int)strlen(name);

    if (name_len > 255)
        name_len = 255;

    hdr[0] = WIFI_MAGIC0;
    hdr[1] = WIFI_MAGIC1;
    hdr[2] = WIFI_MAGIC2;
    hdr[3] = WIFI_MAGIC3;
    hdr[4] = type;
    hdr[5] = (unsigned char)name_len;
    hdr[6] = (unsigned char)(len & 0xFF);
    hdr[7] = (unsigned char)((len >> 8) & 0xFF);
    hdr[8] = (unsigned char)((len >> 16) & 0xFF);
    hdr[9] = (unsigned char)((len >> 24) & 0xFF);
    memcpy(hdr + 10, name, name_len);

    return send_all(hdr, 10 + name_len);
}

static int send_checksum(unsigned int checksum)
{
    unsigned char tail[4];
    tail[0] = (unsigned char)(checksum & 0xFF);
    tail[1] = (unsigned char)((checksum >> 8) & 0xFF);
    tail[2] = (unsigned char)((checksum >> 16) & 0xFF);
    tail[3] = (unsigned char)((checksum >> 24) & 0xFF);
    return send_all(tail, 4);
}

int wifi_exfil_begin(const char *host, unsigned short port)
{
    WIFI_WSADATA wsa;
    WIFI_SOCKADDR_IN addr;
    UINT_PTR s;
    unsigned long ip;

    wifi_exfil_end();

    if (!load_ws2())
        return 0;

    memset(&wsa, 0, sizeof(wsa));
    if (g_WSAStartup(0x0202, &wsa) != 0) {
        FreeLibrary(g_ws2);
        g_ws2 = NULL;
        return 0;
    }
    g_started = 1;

    s = g_socket(WIFI_AF_INET, WIFI_SOCK_STREAM, WIFI_IPPROTO_TCP);
    if (s == WIFI_INVALID_SOCK)
        goto fail;

    ip = parse_ipv4(host);
    if (ip == 0xFFFFFFFFUL)
        goto fail;

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = WIFI_AF_INET;
    addr.sin_port = swap16(port);
    addr.sin_addr = ip;

    if (g_connect(s, &addr, (int)sizeof(addr)) != 0)
        goto fail;

    g_sock = s;
    g_connected = 1;
    return 1;

fail:
    if (s != WIFI_INVALID_SOCK)
        g_closesocket(s);
    wifi_exfil_end();
    return 0;
}

int wifi_exfil_send_mem(unsigned char type, const char *name,
                        const void *data, unsigned int len)
{
    const unsigned char *p = (const unsigned char *)data;
    unsigned int i;
    unsigned int checksum = 0;

    if (!g_connected)
        return 0;
    if (!send_header(type, name, len))
        return 0;
    if (len && !send_all(data, len))
        return 0;
    for (i = 0; i < len; i++)
        checksum += p[i];
    return send_checksum(checksum);
}

int wifi_exfil_send_file(unsigned char type, const char *name,
                         const wchar_t *path)
{
    HANDLE h;
    DWORD hi = 0;
    DWORD lo;
    DWORD done;
    unsigned char buf[4096];
    unsigned int checksum = 0;
    unsigned int i;

    if (!g_connected)
        return 0;

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;

    lo = GetFileSize(h, &hi);
    if (lo == INVALID_FILE_SIZE || hi != 0) {
        CloseHandle(h);
        return 0;
    }

    if (!send_header(type, name, (unsigned int)lo)) {
        CloseHandle(h);
        return 0;
    }

    for (;;) {
        if (!ReadFile(h, buf, sizeof(buf), &done, NULL)) {
            CloseHandle(h);
            return 0;
        }
        if (done == 0)
            break;
        for (i = 0; i < done; i++)
            checksum += buf[i];
        if (!send_all(buf, done)) {
            CloseHandle(h);
            return 0;
        }
    }

    CloseHandle(h);
    return send_checksum(checksum);
}

void wifi_exfil_end(void)
{
    if (g_connected && g_sock != WIFI_INVALID_SOCK)
        g_closesocket(g_sock);

    g_sock = WIFI_INVALID_SOCK;
    g_connected = 0;

    if (g_started && g_WSACleanup) {
        g_WSACleanup();
        g_started = 0;
    }

    if (g_ws2) {
        FreeLibrary(g_ws2);
        g_ws2 = NULL;
    }

    g_WSAStartup = 0;
    g_WSACleanup = 0;
    g_socket = 0;
    g_connect = 0;
    g_send = 0;
    g_closesocket = 0;
}
