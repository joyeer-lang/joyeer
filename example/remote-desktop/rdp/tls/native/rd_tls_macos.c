#if defined(__APPLE__)

#include "rd_tls_native.h"

#include <os/lock.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

static os_unfair_lock g_tls_lock = OS_UNFAIR_LOCK_INIT;
static SSL_CTX* g_default_server_ctx = NULL;

static SSL_CTX* get_or_create_default_server_ctx(void) {
    os_unfair_lock_lock(&g_tls_lock);
    SSL_CTX* existing = g_default_server_ctx;
    if (existing != NULL) {
        SSL_CTX_up_ref(existing);
        os_unfair_lock_unlock(&g_tls_lock);
        return existing;
    }
    os_unfair_lock_unlock(&g_tls_lock);

    SSL_CTX* ctx = SSL_CTX_new(TLS_server_method());
    if (ctx == NULL) return NULL;
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);

    EVP_PKEY* pkey = EVP_RSA_gen(2048);
    if (pkey == NULL) {
        SSL_CTX_free(ctx);
        return NULL;
    }

    X509* x509 = X509_new();
    if (x509 == NULL) {
        EVP_PKEY_free(pkey);
        SSL_CTX_free(ctx);
        return NULL;
    }
    X509_set_version(x509, 2); // X.509 v3
    ASN1_INTEGER_set(X509_get_serialNumber(x509), (long)time(NULL));
    X509_gmtime_adj(X509_getm_notBefore(x509), -86400L);
    X509_gmtime_adj(X509_getm_notAfter(x509), 365L * 86400L);
    X509_set_pubkey(x509, pkey);

    char hostname[128] = "joyeer-macos-rdp";
    if (gethostname(hostname, sizeof(hostname) - 1) == 0) {
        hostname[sizeof(hostname) - 1] = '\0';
        if (hostname[0] == '\0') strcpy(hostname, "joyeer-macos-rdp");
    }

    X509_NAME* name = X509_get_subject_name(x509);
    X509_NAME_add_entry_by_txt(name, "O", MBSTRING_ASC, (const unsigned char*)"Joyeer Remote Desktop", -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const unsigned char*)hostname, -1, -1, 0);
    X509_set_issuer_name(x509, name);

    // Add X.509 v3 extensions expected by Windows Schannel / mstsc.exe.
    X509V3_CTX v3ctx;
    X509V3_set_ctx_nodb(&v3ctx);
    X509V3_set_ctx(&v3ctx, x509, x509, NULL, NULL, 0);
    const char* ext_specs[3][2] = {
        {"basicConstraints", "CA:FALSE"},
        {"keyUsage", "digitalSignature,keyEncipherment"},
        {"extendedKeyUsage", "serverAuth"},
    };
    for (int i = 0; i < 3; ++i) {
        X509_EXTENSION* ext = X509V3_EXT_conf_nid(NULL, &v3ctx, OBJ_txt2nid(ext_specs[i][0]), ext_specs[i][1]);
        if (ext != NULL) {
            X509_add_ext(x509, ext, -1);
            X509_EXTENSION_free(ext);
        }
    }

    if (X509_sign(x509, pkey, EVP_sha256()) == 0 ||
        SSL_CTX_use_certificate(ctx, x509) != 1 ||
        SSL_CTX_use_PrivateKey(ctx, pkey) != 1 ||
        SSL_CTX_check_private_key(ctx) != 1) {
        X509_free(x509);
        EVP_PKEY_free(pkey);
        SSL_CTX_free(ctx);
        return NULL;
    }
    X509_free(x509);
    EVP_PKEY_free(pkey);

    os_unfair_lock_lock(&g_tls_lock);
    if (g_default_server_ctx == NULL) {
        g_default_server_ctx = ctx;
        SSL_CTX_up_ref(g_default_server_ctx);
        os_unfair_lock_unlock(&g_tls_lock);
        return ctx;
    }
    SSL_CTX* winner = g_default_server_ctx;
    SSL_CTX_up_ref(winner);
    os_unfair_lock_unlock(&g_tls_lock);
    SSL_CTX_free(ctx);
    return winner;
}

int64_t joyeer_rdp_default_server_ssl_ctx(void) {
    return (int64_t)(uintptr_t)get_or_create_default_server_ctx();
}

#endif // defined(__APPLE__)
