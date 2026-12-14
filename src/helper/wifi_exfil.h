/*
 * wifi_exfil.h - optional WiFi exfiltration for the Zune 30 NOR helper
 *
 * Sends the dump/log files to a host over TCP so the device does not depend
 * on MTP or a removable filesystem.  This is opt-in: the helper defaults to
 * USE_WIFI_EXFIL=0.
 *
 * Wire format (all little-endian):
 *
 *   "Z30W"        4 bytes
 *   type          1 byte   (1=log, 2=eboot, 3=nor, 4=iim, 5=regs, 6=other)
 *   name_len      1 byte
 *   data_len      4 bytes
 *   name          name_len bytes (ASCII)
 *   data          data_len bytes
 *   checksum      4 bytes  (sum of data bytes, modulo 2^32)
 *
 * The receiver is src/tools/wifi_receive.py.
 */

#ifndef WIFI_EXFIL_H
#define WIFI_EXFIL_H

#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Connect to host:port.  Returns 1 on success, 0 on failure. */
int wifi_exfil_begin(const char *host, unsigned short port);

/* Send one file as a framed message.  Returns 1 on success, 0 on failure. */
int wifi_exfil_send_file(unsigned char type, const char *name,
                         const wchar_t *path);

/* Send an in-memory buffer as a framed message. */
int wifi_exfil_send_mem(unsigned char type, const char *name,
                        const void *data, unsigned int len);

/* Close the socket and release Winsock. */
void wifi_exfil_end(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_EXFIL_H */
