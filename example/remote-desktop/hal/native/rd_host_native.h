#ifndef JOYEER_RD_HOST_NATIVE_H
#define JOYEER_RD_HOST_NATIVE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Status codes shared across the remote-desktop Host HAL C ABI.
#define RD_HOST_OK                    0
#define RD_HOST_ERR_INVALID_ARGUMENT (-1)
#define RD_HOST_ERR_INVALID_HANDLE   (-2)
#define RD_HOST_ERR_PLATFORM         (-3)
#define RD_HOST_ERR_UNSUPPORTED      (-4)
#define RD_HOST_ERR_BUFFER_TOO_SMALL (-5)
#define RD_HOST_ERR_PERMISSION       (-6)

// Codec identifiers matching JRDP wire capability bits.
#define RD_CODEC_H264 1u
#define RD_CODEC_HEVC 2u

// Host creation flags.
#define RD_HOST_FLAG_HIDE_CURSOR         (1u << 0)
#define RD_HOST_FLAG_USE_VIRTUAL_DISPLAY (1u << 1)
#define RD_HOST_FLAG_SYNTHETIC_ONLY      (1u << 2)

// Encoded frame metadata header written to out_meta_24b (little-endian):
//   [0..3]   uint32_t width
//   [4..7]   uint32_t height
//   [8..11]  uint32_t flags (bit 0 = keyframe)
//   [12..15] uint32_t codec (RD_CODEC_H264 or RD_CODEC_HEVC)
//   [16..23] uint64_t capture_timestamp_ns
#define RD_HOST_FRAME_META_BYTES 24
#define RD_HOST_FRAME_FLAG_KEYFRAME (1u << 0)

// Cursor shape header written to out_header_16b (little-endian):
//   [0..3]   uint32_t seed
//   [4..5]   uint16_t width
//   [6..7]   uint16_t height
//   [8..9]   uint16_t hotspot_x
//   [10..11] uint16_t hotspot_y
//   [12..15] uint32_t flags (bit 0 = visible)
#define RD_HOST_CURSOR_HEADER_BYTES 16
#define RD_HOST_CURSOR_FLAG_VISIBLE (1u << 0)

// Modifier bitmask matching JRDP KeyEventMessage.
#define RD_MOD_SHIFT     (1u << 0)
#define RD_MOD_CTRL      (1u << 1)
#define RD_MOD_ALT       (1u << 2)
#define RD_MOD_META      (1u << 3)
#define RD_MOD_CAPS_LOCK (1u << 4)

// Mouse button IDs matching JRDP MouseButtonMessage.
#define RD_MOUSE_LEFT    0u
#define RD_MOUSE_RIGHT   1u
#define RD_MOUSE_MIDDLE  2u
#define RD_MOUSE_BACK    3u
#define RD_MOUSE_FORWARD 4u

// Creates a macOS host capture + VideoToolbox encoder session.
// `vt_output_cb` is the Joyeer `@c_callback()` address invoked on Apple's
// VideoToolbox worker thread with (session_ptr, capture_ts_ns, status, info_flags, sample_buffer).
// Returns an opaque positive handle (> 0) on success, or a negative RD_HOST_ERR_*.
int64_t joyeer_rd_host_create(
    uint32_t width,
    uint32_t height,
    uint32_t dpi_scale_milli,
    uint32_t fps,
    uint32_t bitrate_bps,
    uint32_t codec,
    uint32_t flags,
    int64_t vt_output_cb);

// Helpers called from the Joyeer VideoToolbox `@c_callback()` and HAL layer.
uint32_t joyeer_rd_host_session_codec(int64_t session_ptr);
void joyeer_rd_host_push_encoded_frame(
    int64_t session_ptr,
    uint32_t keyframe,
    uint64_t capture_ts_ns,
    const uint8_t* bytes,
    int64_t len);
int32_t joyeer_rd_host_pixel_dims(int64_t handle, uint8_t* out_dims_8b);
int32_t joyeer_rd_host_display_size(int64_t handle, uint8_t* out_size_8b);
int32_t joyeer_rd_host_encode_pixel_buffer(
    int64_t handle,
    int64_t pixel_buffer,
    uint64_t capture_ts_ns,
    bool force_keyframe,
    bool complete_frames);

// Deterministically stops capture, invalidates VideoToolbox, releases any
// CGVirtualDisplay, and frees the slot. Safe to call on invalid handles (no-op).
void joyeer_rd_host_destroy(int64_t handle);

// Starts live ScreenCaptureKit capture (no-op success when created with SYNTHETIC_ONLY).
int32_t joyeer_rd_host_start_capture(int64_t handle);

// Stops live ScreenCaptureKit capture.
int32_t joyeer_rd_host_stop_capture(int64_t handle);

// Waits up to timeout_ms for the next Annex-B encoded frame.
// Returns > 0 (byte count written to out_bytes), 0 on timeout, or negative error.
int32_t joyeer_rd_host_poll_encoded_frame(
    int64_t handle,
    int32_t timeout_ms,
    uint8_t* out_meta_24b,
    uint8_t* out_bytes,
    int32_t out_cap);

// Requests an immediate hardware IDR keyframe on the next encoded frame.
int32_t joyeer_rd_host_request_idr(int64_t handle);

// Updates the VideoToolbox target average bitrate dynamically (bits/sec).
int32_t joyeer_rd_host_set_bitrate(int64_t handle, uint32_t bitrate_bps);

// Reconfigures display & encoder dimensions/HiDPI (updates CGVirtualDisplay if active).
int32_t joyeer_rd_host_reconfigure_display(
    int64_t handle,
    uint32_t logical_width,
    uint32_t logical_height,
    uint32_t dpi_scale_milli);

// Mouse move & button injection via CGEventCreateMouseEvent (takes CGPoint by value).
// Keyboard, Unicode, scroll wheel, and aspect-fit coordinate scaling live in pure Joyeer.
int32_t joyeer_rd_host_inject_mouse_move(int64_t handle, int32_t x, int32_t y, bool relative);
int32_t joyeer_rd_host_inject_mouse_button(int64_t handle, uint32_t button, bool pressed);

// Polls NSCursor shape when cursor seed differs from last_seed (premultiplied RGBA;
// un-premultiplication runs in Joyeer).
// Returns > 0 (RGBA byte count), 0 if unchanged/unavailable, or negative error.
int32_t joyeer_rd_host_poll_cursor_shape(
    int64_t handle,
    uint32_t last_seed,
    uint8_t* out_header_16b,
    uint8_t* out_rgba,
    int32_t out_rgba_cap);

// Polls NSPasteboard UTF-8 string when changeCount differs from last_change_count.
// Writes new int64 changeCount LE to out_change_count_8b.
// Returns >= 0 (UTF-8 byte length; RD_HOST_CLIPBOARD_UNCHANGED if unchanged), or negative error.
#define RD_HOST_CLIPBOARD_UNCHANGED (-100)
int32_t joyeer_rd_host_poll_clipboard_utf8(
    int64_t handle,
    int64_t last_change_count,
    uint8_t* out_change_count_8b,
    uint8_t* out_utf8,
    int32_t out_cap);

// Writes a UTF-8 string to NSPasteboard.
int32_t joyeer_rd_host_set_clipboard_utf8(
    int64_t handle,
    const uint8_t* utf8,
    int64_t utf8_len);

#ifdef __cplusplus
}
#endif

#endif // JOYEER_RD_HOST_NATIVE_H
