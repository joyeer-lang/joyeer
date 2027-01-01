#ifndef JOYEER_HTTP_NATIVE_H
#define JOYEER_HTTP_NATIVE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JOYEER_WS_KIND_TEXT   0u
#define JOYEER_WS_KIND_BINARY 1u
#define JOYEER_WS_KIND_CLOSED 2u

// Close either an HTTP stream handle or a WebSocket handle. Idempotent on 0.
void joyeer_http_close(int64_t handle);

// Open an HTTP/HTTPS streaming request and wait for the response status code.
// Writes status code (4 bytes LE) into out_status_4b.
// On failure, writes UTF-8 error message into out_err (length in out_err_len_4b) and returns 0.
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
    uint8_t* out_err_len_4b);

// Read the next available chunk of response bytes (up to max_bytes).
// Returns: >0 bytes read, 0 on EOF, <0 on error (message written to out_err).
int32_t joyeer_http_read(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

// Open a ws:// or wss:// WebSocket connection and complete the RFC 6455 handshake.
// Returns non-zero handle on success, or 0 on error (HTTP upgrade rejections include "HTTP <code>").
int64_t joyeer_ws_open(
    int32_t use_tls,
    const uint8_t* host_utf8, int64_t host_len,
    int32_t port,
    const uint8_t* path_utf8, int64_t path_len,
    const uint8_t* headers_utf8, int64_t headers_len,
    int32_t timeout_ms,
    const uint8_t* user_agent_utf8, int64_t user_agent_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

// Send one complete WebSocket message (is_binary: 0=Text, 1=Binary).
// Returns 0 on success, <0 on error.
int32_t joyeer_ws_send(
    int64_t handle,
    int32_t is_binary,
    const uint8_t* data, int64_t data_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

// Receive one complete WebSocket message.
// Writes JOYEER_WS_KIND_* (4 bytes LE) into out_kind_4b.
// Returns >=0 payload byte length on success, or <0 on error.
int32_t joyeer_ws_recv(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_kind_4b,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

// Initiate graceful WebSocket close (send close frame without tearing down handle).
int32_t joyeer_ws_shutdown(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

// Complete graceful WebSocket close (send close frame and wait briefly for peer close).
int32_t joyeer_ws_close(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b);

#ifdef __cplusplus
}
#endif

#endif /* JOYEER_HTTP_NATIVE_H */
