#ifndef JOYEER_RDP_TLS_NATIVE_H
#define JOYEER_RDP_TLS_NATIVE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns a process-cached OpenSSL 3 server SSL_CTX* (with refcount incremented;
// caller releases via SSL_CTX_free) holding an in-memory self-signed RSA-2048
// X.509 v3 certificate suitable for Windows mstsc.exe, or 0 on failure.
int64_t joyeer_rdp_default_server_ssl_ctx(void);

#ifdef __cplusplus
}
#endif

#endif // JOYEER_RDP_TLS_NATIVE_H
