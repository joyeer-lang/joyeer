#if defined(__linux__)

#include "http_native.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Minimal runtime-loaded libcurl ABI (no compile-time libcurl-dev header required).
typedef void CURL;
typedef void CURLM;
typedef int CURLcode;
typedef int CURLMcode;

struct curl_slist {
    char* data;
    struct curl_slist* next;
};

struct curl_ws_frame {
    int age;
    int flags;
    int64_t offset;
    int64_t bytesleft;
    size_t len;
};

#define CURLE_OK               0
#define CURLE_AGAIN            81
#define CURLM_OK               0
#define CURL_GLOBAL_DEFAULT    3L

#define CURLOPT_URL            10002
#define CURLOPT_USERAGENT      10018
#define CURLOPT_HTTPHEADER     10023
#define CURLOPT_CUSTOMREQUEST  10036
#define CURLOPT_POSTFIELDS     10015
#define CURLOPT_POSTFIELDSIZE  60
#define CURLOPT_WRITEFUNCTION  20011
#define CURLOPT_WRITEDATA      10001
#define CURLOPT_FOLLOWLOCATION 52
#define CURLOPT_TIMEOUT_MS     155
#define CURLOPT_CONNECTTIMEOUT_MS 156
#define CURLOPT_NOSIGNAL       99
#define CURLOPT_CONNECT_ONLY   141

#define CURLINFO_RESPONSE_CODE 0x200002

#define CURLWS_TEXT            (1 << 0)
#define CURLWS_BINARY          (1 << 1)
#define CURLWS_CONT            (1 << 2)
#define CURLWS_CLOSE           (1 << 3)
#define CURLWS_PING            (1 << 4)
#define CURLWS_PONG            (1 << 6)

typedef CURLcode (*curl_global_init_fn)(long);
typedef CURL* (*curl_easy_init_fn)(void);
typedef void (*curl_easy_cleanup_fn)(CURL*);
typedef CURLcode (*curl_easy_setopt_fn)(CURL*, int, ...);
typedef CURLcode (*curl_easy_perform_fn)(CURL*);
typedef CURLcode (*curl_easy_getinfo_fn)(CURL*, int, ...);
typedef const char* (*curl_easy_strerror_fn)(CURLcode);
typedef struct curl_slist* (*curl_slist_append_fn)(struct curl_slist*, const char*);
typedef void (*curl_slist_free_all_fn)(struct curl_slist*);
typedef CURLM* (*curl_multi_init_fn)(void);
typedef CURLMcode (*curl_multi_cleanup_fn)(CURLM*);
typedef CURLMcode (*curl_multi_add_handle_fn)(CURLM*, CURL*);
typedef CURLMcode (*curl_multi_remove_handle_fn)(CURLM*, CURL*);
typedef CURLMcode (*curl_multi_perform_fn)(CURLM*, int*);
typedef CURLMcode (*curl_multi_poll_fn)(CURLM*, void*, unsigned int, int, int*);
typedef CURLcode (*curl_ws_send_fn)(CURL*, const void*, size_t, size_t*, int64_t, unsigned int);
typedef CURLcode (*curl_ws_recv_fn)(CURL*, void*, size_t, size_t*, const struct curl_ws_frame**);

typedef struct CurlApi {
    bool initialized;
    bool available;
    void* lib;
    curl_global_init_fn global_init;
    curl_easy_init_fn easy_init;
    curl_easy_cleanup_fn easy_cleanup;
    curl_easy_setopt_fn easy_setopt;
    curl_easy_perform_fn easy_perform;
    curl_easy_getinfo_fn easy_getinfo;
    curl_easy_strerror_fn easy_strerror;
    curl_slist_append_fn slist_append;
    curl_slist_free_all_fn slist_free_all;
    curl_multi_init_fn multi_init;
    curl_multi_cleanup_fn multi_cleanup;
    curl_multi_add_handle_fn multi_add_handle;
    curl_multi_remove_handle_fn multi_remove_handle;
    curl_multi_perform_fn multi_perform;
    curl_multi_poll_fn multi_poll;
    curl_ws_send_fn ws_send;
    curl_ws_recv_fn ws_recv;
} CurlApi;

static pthread_mutex_t g_linux_http_lock = PTHREAD_MUTEX_INITIALIZER;
static CurlApi g_curl;

static void linux_write_u32_le(uint8_t* dst, uint32_t v) {
    if (!dst) return;
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void linux_write_err(
    const char* msg, uint8_t* out_err, int32_t out_err_cap, uint8_t* out_err_len_4b) {
    if (!msg) msg = "HTTP error";
    size_t len = strlen(msg);
    if (!out_err || out_err_cap <= 0) {
        linux_write_u32_le(out_err_len_4b, 0);
        return;
    }
    if (len > (size_t)out_err_cap) len = (size_t)out_err_cap;
    memcpy(out_err, msg, len);
    linux_write_u32_le(out_err_len_4b, (uint32_t)len);
}

static bool curl_ensure_loaded(uint8_t* out_err, int32_t out_err_cap, uint8_t* out_err_len_4b) {
    pthread_mutex_lock(&g_linux_http_lock);
    if (!g_curl.initialized) {
        g_curl.initialized = true;
        void* lib = dlopen("libcurl.so.4", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) lib = dlopen("libcurl.so", RTLD_LAZY | RTLD_LOCAL);
        if (lib) {
            g_curl.lib = lib;
            g_curl.global_init = (curl_global_init_fn)dlsym(lib, "curl_global_init");
            g_curl.easy_init = (curl_easy_init_fn)dlsym(lib, "curl_easy_init");
            g_curl.easy_cleanup = (curl_easy_cleanup_fn)dlsym(lib, "curl_easy_cleanup");
            g_curl.easy_setopt = (curl_easy_setopt_fn)dlsym(lib, "curl_easy_setopt");
            g_curl.easy_perform = (curl_easy_perform_fn)dlsym(lib, "curl_easy_perform");
            g_curl.easy_getinfo = (curl_easy_getinfo_fn)dlsym(lib, "curl_easy_getinfo");
            g_curl.easy_strerror = (curl_easy_strerror_fn)dlsym(lib, "curl_easy_strerror");
            g_curl.slist_append = (curl_slist_append_fn)dlsym(lib, "curl_slist_append");
            g_curl.slist_free_all = (curl_slist_free_all_fn)dlsym(lib, "curl_slist_free_all");
            g_curl.multi_init = (curl_multi_init_fn)dlsym(lib, "curl_multi_init");
            g_curl.multi_cleanup = (curl_multi_cleanup_fn)dlsym(lib, "curl_multi_cleanup");
            g_curl.multi_add_handle = (curl_multi_add_handle_fn)dlsym(lib, "curl_multi_add_handle");
            g_curl.multi_remove_handle = (curl_multi_remove_handle_fn)dlsym(lib, "curl_multi_remove_handle");
            g_curl.multi_perform = (curl_multi_perform_fn)dlsym(lib, "curl_multi_perform");
            g_curl.multi_poll = (curl_multi_poll_fn)dlsym(lib, "curl_multi_poll");
            g_curl.ws_send = (curl_ws_send_fn)dlsym(lib, "curl_ws_send");
            g_curl.ws_recv = (curl_ws_recv_fn)dlsym(lib, "curl_ws_recv");
            if (g_curl.global_init && g_curl.easy_init && g_curl.easy_cleanup &&
                g_curl.easy_setopt && g_curl.easy_getinfo && g_curl.slist_append &&
                g_curl.slist_free_all && g_curl.multi_init && g_curl.multi_cleanup &&
                g_curl.multi_add_handle && g_curl.multi_remove_handle &&
                g_curl.multi_perform && g_curl.multi_poll) {
                g_curl.global_init(CURL_GLOBAL_DEFAULT);
                g_curl.available = true;
            }
        }
    }
    bool ok = g_curl.available;
    pthread_mutex_unlock(&g_linux_http_lock);
    if (!ok) {
        linux_write_err("libcurl.so.4 is not installed on this Linux system", out_err, out_err_cap, out_err_len_4b);
    }
    return ok;
}

typedef struct LinuxHttpHandle {
    int is_ws;
    CURL* easy;
    CURLM* multi;
    struct curl_slist* headers;
    uint8_t* body_copy;
    uint8_t* buf;
    size_t buf_len;
    size_t buf_cap;
    int running;
    int timeout_ms;
    pthread_mutex_t io_lock;
} LinuxHttpHandle;

static size_t linux_curl_write_cb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    LinuxHttpHandle* h = (LinuxHttpHandle*)userdata;
    size_t n = size * nmemb;
    if (n == 0) return 0;
    if (h->buf_len + n > h->buf_cap) {
        size_t next = (h->buf_cap == 0) ? 16384u : (h->buf_cap * 2u);
        while (next < h->buf_len + n) next *= 2u;
        uint8_t* grown = (uint8_t*)realloc(h->buf, next);
        if (!grown) return 0;
        h->buf = grown;
        h->buf_cap = next;
    }
    memcpy(h->buf + h->buf_len, ptr, n);
    h->buf_len += n;
    return n;
}

static char* linux_build_url(
    const char* scheme,
    const uint8_t* host_utf8, int64_t host_len,
    int32_t port,
    const uint8_t* path_utf8, int64_t path_len) {
    size_t cap = (size_t)host_len + (size_t)path_len + 64u;
    char* url = (char*)malloc(cap);
    if (!url) return NULL;
    const char* slash = (path_len > 0 && path_utf8[0] == '/') ? "" : "/";
    snprintf(url, cap, "%s://%.*s:%d%s%.*s",
        scheme, (int)host_len, (const char*)host_utf8, port,
        slash, (int)path_len, (const char*)path_utf8);
    return url;
}

static struct curl_slist* linux_build_headers(const uint8_t* headers_utf8, int64_t headers_len) {
    if (!headers_utf8 || headers_len <= 0) return NULL;
    struct curl_slist* list = NULL;
    int64_t pos = 0;
    while (pos < headers_len) {
        int64_t start = pos;
        while (pos < headers_len && headers_utf8[pos] != '\n') pos++;
        int64_t end = pos;
        if (pos < headers_len && headers_utf8[pos] == '\n') pos++;
        while (end > start && (headers_utf8[end - 1] == '\r' || headers_utf8[end - 1] == ' ')) end--;
        while (start < end && headers_utf8[start] == ' ') start++;
        if (end <= start) continue;
        size_t len = (size_t)(end - start);
        char* line = (char*)malloc(len + 1u);
        if (!line) continue;
        memcpy(line, headers_utf8 + start, len);
        line[len] = 0;
        list = g_curl.slist_append(list, line);
        free(line);
    }
    return list;
}

void joyeer_http_close(int64_t handle) {
    if (handle == 0) return;
    LinuxHttpHandle* h = (LinuxHttpHandle*)(intptr_t)handle;
    if (h->multi && h->easy) {
        g_curl.multi_remove_handle(h->multi, h->easy);
        g_curl.multi_cleanup(h->multi);
    }
    if (h->easy) g_curl.easy_cleanup(h->easy);
    if (h->headers) g_curl.slist_free_all(h->headers);
    free(h->body_copy);
    free(h->buf);
    pthread_mutex_destroy(&h->io_lock);
    free(h);
}

int64_t joyeer_http_open(
    const uint8_t* method_utf8, int64_t method_len,
    int32_t use_tls,
    const uint8_t* host_utf8, int64_t host_len,
    int32_t port,
    const uint8_t* path_utf8, int64_t path_len,
    const uint8_t* headers_utf8, int64_t headers_len,
    const uint8_t* body_bytes, int64_t body_len,
    int32_t timeout_ms,
    const uint8_t* user_agent_utf8, int64_t user_agent_len,
    uint8_t* out_status_4b,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_status_4b, 0);
    linux_write_u32_le(out_err_len_4b, 0);
    if (!curl_ensure_loaded(out_err, out_err_cap, out_err_len_4b)) return 0;

    LinuxHttpHandle* h = (LinuxHttpHandle*)calloc(1, sizeof(LinuxHttpHandle));
    if (!h) {
        linux_write_err("out of memory", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }
    pthread_mutex_init(&h->io_lock, NULL);
    h->timeout_ms = timeout_ms;
    h->easy = g_curl.easy_init();
    h->multi = g_curl.multi_init();
    if (!h->easy || !h->multi) {
        joyeer_http_close((int64_t)(intptr_t)h);
        linux_write_err("curl_easy_init/curl_multi_init failed", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }

    char* url = linux_build_url(use_tls ? "https" : "http", host_utf8, host_len, port, path_utf8, path_len);
    char* method = (char*)malloc((size_t)method_len + 1u);
    char* ua = (char*)malloc((size_t)(user_agent_len > 0 ? user_agent_len : 14) + 1u);
    if (!url || !method || !ua) {
        free(url); free(method); free(ua);
        joyeer_http_close((int64_t)(intptr_t)h);
        linux_write_err("out of memory", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }
    memcpy(method, method_utf8, (size_t)method_len);
    method[method_len] = 0;
    if (user_agent_len > 0 && user_agent_utf8) {
        memcpy(ua, user_agent_utf8, (size_t)user_agent_len);
        ua[user_agent_len] = 0;
    } else {
        strcpy(ua, "JoyeerHttp/1.0");
    }

    g_curl.easy_setopt(h->easy, CURLOPT_URL, url);
    g_curl.easy_setopt(h->easy, CURLOPT_CUSTOMREQUEST, method);
    g_curl.easy_setopt(h->easy, CURLOPT_USERAGENT, ua);
    g_curl.easy_setopt(h->easy, CURLOPT_FOLLOWLOCATION, 1L);
    g_curl.easy_setopt(h->easy, CURLOPT_NOSIGNAL, 1L);
    g_curl.easy_setopt(h->easy, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
    g_curl.easy_setopt(h->easy, CURLOPT_WRITEFUNCTION, linux_curl_write_cb);
    g_curl.easy_setopt(h->easy, CURLOPT_WRITEDATA, h);

    h->headers = linux_build_headers(headers_utf8, headers_len);
    if (h->headers) {
        g_curl.easy_setopt(h->easy, CURLOPT_HTTPHEADER, h->headers);
    }
    if (body_len > 0 && body_bytes) {
        h->body_copy = (uint8_t*)malloc((size_t)body_len);
        if (!h->body_copy) {
            free(url); free(method); free(ua);
            joyeer_http_close((int64_t)(intptr_t)h);
            linux_write_err("out of memory", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        memcpy(h->body_copy, body_bytes, (size_t)body_len);
        g_curl.easy_setopt(h->easy, CURLOPT_POSTFIELDS, h->body_copy);
        g_curl.easy_setopt(h->easy, CURLOPT_POSTFIELDSIZE, (long)body_len);
    }

    free(url);
    free(method);
    free(ua);

    g_curl.multi_add_handle(h->multi, h->easy);
    h->running = 1;
    long status = 0;
    while (h->running > 0 && status == 0 && h->buf_len == 0) {
        CURLMcode mc = g_curl.multi_perform(h->multi, &h->running);
        if (mc != CURLM_OK) {
            joyeer_http_close((int64_t)(intptr_t)h);
            linux_write_err("curl_multi_perform failed", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        g_curl.easy_getinfo(h->easy, CURLINFO_RESPONSE_CODE, &status);
        if (status != 0 || h->buf_len > 0 || h->running == 0) break;
        g_curl.multi_poll(h->multi, NULL, 0, 100, NULL);
    }
    g_curl.easy_getinfo(h->easy, CURLINFO_RESPONSE_CODE, &status);
    if (status == 0) {
        joyeer_http_close((int64_t)(intptr_t)h);
        linux_write_err("HTTP connection failed", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }
    linux_write_u32_le(out_status_4b, (uint32_t)status);
    return (int64_t)(intptr_t)h;
}

int32_t joyeer_http_read(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_err_len_4b, 0);
    if (handle == 0 || !out_buf || max_bytes <= 0) {
        linux_write_err("invalid HTTP read arguments", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }
    LinuxHttpHandle* h = (LinuxHttpHandle*)(intptr_t)handle;
    while (h->buf_len == 0 && h->running > 0) {
        CURLMcode mc = g_curl.multi_perform(h->multi, &h->running);
        if (mc != CURLM_OK) {
            linux_write_err("curl_multi_perform failed", out_err, out_err_cap, out_err_len_4b);
            return -1;
        }
        if (h->buf_len > 0 || h->running == 0) break;
        g_curl.multi_poll(h->multi, NULL, 0, 100, NULL);
    }
    if (h->buf_len == 0) return 0;
    size_t take = (h->buf_len > (size_t)max_bytes) ? (size_t)max_bytes : h->buf_len;
    memcpy(out_buf, h->buf, take);
    if (take < h->buf_len) {
        memmove(h->buf, h->buf + take, h->buf_len - take);
    }
    h->buf_len -= take;
    return (int32_t)take;
}

int64_t joyeer_ws_open(
    int32_t use_tls,
    const uint8_t* host_utf8, int64_t host_len,
    int32_t port,
    const uint8_t* path_utf8, int64_t path_len,
    const uint8_t* headers_utf8, int64_t headers_len,
    int32_t timeout_ms,
    const uint8_t* user_agent_utf8, int64_t user_agent_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_err_len_4b, 0);
    if (!curl_ensure_loaded(out_err, out_err_cap, out_err_len_4b)) return 0;
    if (!g_curl.ws_send || !g_curl.ws_recv || !g_curl.easy_perform) {
        linux_write_err("installed libcurl does not support WebSocket (requires libcurl >= 7.86)", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }

    LinuxHttpHandle* h = (LinuxHttpHandle*)calloc(1, sizeof(LinuxHttpHandle));
    if (!h) {
        linux_write_err("out of memory", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }
    pthread_mutex_init(&h->io_lock, NULL);
    h->is_ws = 1;
    h->timeout_ms = timeout_ms;
    h->easy = g_curl.easy_init();
    if (!h->easy) {
        joyeer_http_close((int64_t)(intptr_t)h);
        linux_write_err("curl_easy_init failed", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }

    char* url = linux_build_url(use_tls ? "wss" : "ws", host_utf8, host_len, port, path_utf8, path_len);
    char* ua = (char*)malloc((size_t)(user_agent_len > 0 ? user_agent_len : 14) + 1u);
    if (!url || !ua) {
        free(url); free(ua);
        joyeer_http_close((int64_t)(intptr_t)h);
        linux_write_err("out of memory", out_err, out_err_cap, out_err_len_4b);
        return 0;
    }
    if (user_agent_len > 0 && user_agent_utf8) {
        memcpy(ua, user_agent_utf8, (size_t)user_agent_len);
        ua[user_agent_len] = 0;
    } else {
        strcpy(ua, "JoyeerHttp/1.0");
    }

    g_curl.easy_setopt(h->easy, CURLOPT_URL, url);
    g_curl.easy_setopt(h->easy, CURLOPT_USERAGENT, ua);
    g_curl.easy_setopt(h->easy, CURLOPT_CONNECT_ONLY, 2L);
    g_curl.easy_setopt(h->easy, CURLOPT_NOSIGNAL, 1L);
    g_curl.easy_setopt(h->easy, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
    h->headers = linux_build_headers(headers_utf8, headers_len);
    if (h->headers) {
        g_curl.easy_setopt(h->easy, CURLOPT_HTTPHEADER, h->headers);
    }
    free(url);
    free(ua);

    CURLcode res = g_curl.easy_perform(h->easy);
    if (res != CURLE_OK) {
        long status = 0;
        g_curl.easy_getinfo(h->easy, CURLINFO_RESPONSE_CODE, &status);
        if (status > 0 && status != 101) {
            char msg[128];
            snprintf(msg, sizeof(msg), "WebSocket upgrade rejected (HTTP %ld)", status);
            linux_write_err(msg, out_err, out_err_cap, out_err_len_4b);
        } else {
            const char* errstr = g_curl.easy_strerror ? g_curl.easy_strerror(res) : "WebSocket handshake failed";
            linux_write_err(errstr, out_err, out_err_cap, out_err_len_4b);
        }
        joyeer_http_close((int64_t)(intptr_t)h);
        return 0;
    }
    return (int64_t)(intptr_t)h;
}

int32_t joyeer_ws_send(
    int64_t handle,
    int32_t is_binary,
    const uint8_t* data, int64_t data_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_err_len_4b, 0);
    if (handle == 0 || data_len < 0) {
        linux_write_err("WebSocket is closed", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }
    LinuxHttpHandle* h = (LinuxHttpHandle*)(intptr_t)handle;
    size_t sent = 0;
    pthread_mutex_lock(&h->io_lock);
    CURLcode res = g_curl.ws_send(
        h->easy,
        (data_len > 0) ? (const void*)data : (const void*)"",
        (size_t)data_len,
        &sent,
        0,
        is_binary ? CURLWS_BINARY : CURLWS_TEXT);
    pthread_mutex_unlock(&h->io_lock);
    if (res != CURLE_OK) {
        linux_write_err(g_curl.easy_strerror ? g_curl.easy_strerror(res) : "WebSocket send failed",
            out_err, out_err_cap, out_err_len_4b);
        return -1;
    }
    return 0;
}

int32_t joyeer_ws_recv(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_kind_4b,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_kind_4b, JOYEER_WS_KIND_CLOSED);
    linux_write_u32_le(out_err_len_4b, 0);
    if (handle == 0 || !out_buf || max_bytes <= 0) {
        linux_write_err("WebSocket is closed", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }
    LinuxHttpHandle* h = (LinuxHttpHandle*)(intptr_t)handle;
    size_t total = 0;
    uint32_t kind = JOYEER_WS_KIND_TEXT;
    for (;;) {
        size_t nread = 0;
        const struct curl_ws_frame* meta = NULL;
        pthread_mutex_lock(&h->io_lock);
        CURLcode res = g_curl.ws_recv(h->easy, out_buf + total, (size_t)max_bytes - total, &nread, &meta);
        pthread_mutex_unlock(&h->io_lock);
        if (res == CURLE_AGAIN) {
            struct timespec ts = { 0, 5000000L };
            nanosleep(&ts, NULL);
            continue;
        }
        if (res != CURLE_OK) {
            linux_write_err(g_curl.easy_strerror ? g_curl.easy_strerror(res) : "WebSocket receive failed",
                out_err, out_err_cap, out_err_len_4b);
            return -1;
        }
        if (meta && (meta->flags & CURLWS_CLOSE)) {
            linux_write_u32_le(out_kind_4b, JOYEER_WS_KIND_CLOSED);
            return 0;
        }
        if (meta && (meta->flags & CURLWS_BINARY)) kind = JOYEER_WS_KIND_BINARY;
        else if (meta && (meta->flags & CURLWS_TEXT)) kind = JOYEER_WS_KIND_TEXT;
        total += nread;
        if (!meta || (meta->bytesleft == 0 && (meta->flags & CURLWS_CONT) == 0)) {
            linux_write_u32_le(out_kind_4b, kind);
            return (int32_t)total;
        }
        if (total >= (size_t)max_bytes) {
            linux_write_err("WebSocket message exceeds maxBytes", out_err, out_err_cap, out_err_len_4b);
            return -1;
        }
    }
}

int32_t joyeer_ws_shutdown(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    linux_write_u32_le(out_err_len_4b, 0);
    if (handle == 0) return 0;
    LinuxHttpHandle* h = (LinuxHttpHandle*)(intptr_t)handle;
    uint8_t payload[125];
    payload[0] = (uint8_t)((status >> 8) & 0xFFu);
    payload[1] = (uint8_t)(status & 0xFFu);
    size_t rlen = (reason_len > 0 && reason_utf8) ? (size_t)reason_len : 0u;
    if (rlen > 123u) rlen = 123u;
    if (rlen > 0) memcpy(payload + 2, reason_utf8, rlen);
    size_t sent = 0;
    pthread_mutex_lock(&h->io_lock);
    g_curl.ws_send(h->easy, payload, 2u + rlen, &sent, 0, CURLWS_CLOSE);
    pthread_mutex_unlock(&h->io_lock);
    return 0;
}

int32_t joyeer_ws_close(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    return joyeer_ws_shutdown(handle, status, reason_utf8, reason_len, out_err, out_err_cap, out_err_len_4b);
}

#endif /* __linux__ */
