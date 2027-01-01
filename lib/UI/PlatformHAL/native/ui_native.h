#ifndef JOYEER_UI_NATIVE_H
#define JOYEER_UI_NATIVE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define JOYEER_UI_OK                    0
#define JOYEER_UI_ERR_INVALID_ARGUMENT (-1)
#define JOYEER_UI_ERR_INVALID_HANDLE   (-2)
#define JOYEER_UI_ERR_PLATFORM         (-3)
#define JOYEER_UI_ERR_UNSUPPORTED      (-4)

#define JOYEER_UI_WINDOW_RESIZABLE        (1u << 0)
#define JOYEER_UI_WINDOW_HIDDEN           (1u << 1)
#define JOYEER_UI_WINDOW_SOFTWARE_ADAPTER (1u << 2)
#define JOYEER_UI_WINDOW_CUSTOM_TITLEBAR  (1u << 3)

#define JOYEER_UI_EVENT_CLOSE_REQUESTED  1u
#define JOYEER_UI_EVENT_RESIZED          2u
#define JOYEER_UI_EVENT_DPI_CHANGED      3u
#define JOYEER_UI_EVENT_MOUSE_MOVE       4u
#define JOYEER_UI_EVENT_MOUSE_DOWN       5u
#define JOYEER_UI_EVENT_MOUSE_UP         6u
#define JOYEER_UI_EVENT_MOUSE_WHEEL      7u
#define JOYEER_UI_EVENT_KEY_DOWN         8u
#define JOYEER_UI_EVENT_KEY_UP           9u
#define JOYEER_UI_EVENT_TEXT_INPUT       10u
#define JOYEER_UI_EVENT_WAKE_UP          11u
#define JOYEER_UI_EVENT_FOCUS_CHANGED    12u
#define JOYEER_UI_EVENT_TOUCH_BEGAN      13u
#define JOYEER_UI_EVENT_TOUCH_MOVED      14u
#define JOYEER_UI_EVENT_TOUCH_ENDED      15u
#define JOYEER_UI_EVENT_TOUCH_CANCELLED  16u
#define JOYEER_UI_EVENT_APP_LIFECYCLE    17u
#define JOYEER_UI_EVENT_KEYBOARD_INSETS  18u
#define JOYEER_UI_EVENT_SAFE_AREA        19u
#define JOYEER_UI_EVENT_IME_PREEDIT      20u
#define JOYEER_UI_EVENT_IME_COMMIT       21u

#define JOYEER_UI_IME_TEXT_PREEDIT       0u
#define JOYEER_UI_IME_TEXT_COMMIT        1u

#define JOYEER_UI_CURSOR_DEFAULT         0u
#define JOYEER_UI_CURSOR_POINTER         1u
#define JOYEER_UI_CURSOR_IBEAM           2u
#define JOYEER_UI_CURSOR_COL_RESIZE      3u

#define JOYEER_UI_IME_BUF_CAP            1024u
#define JOYEER_UI_IME_COMMIT_QUEUE_CAP   32u

#define JOYEER_UI_LIFECYCLE_ACTIVE         0u
#define JOYEER_UI_LIFECYCLE_INACTIVE       1u
#define JOYEER_UI_LIFECYCLE_BACKGROUND     2u
#define JOYEER_UI_LIFECYCLE_MEMORY_WARNING 3u

#define JOYEER_UI_MOD_SHIFT (1u << 0)
#define JOYEER_UI_MOD_CTRL  (1u << 1)
#define JOYEER_UI_MOD_ALT   (1u << 2)
#define JOYEER_UI_MOD_META  (1u << 3)

#define JOYEER_UI_MOUSE_LEFT   0u
#define JOYEER_UI_MOUSE_RIGHT  1u
#define JOYEER_UI_MOUSE_MIDDLE 2u

#define JOYEER_UI_METRICS_BYTES          20
#define JOYEER_UI_SAFE_AREA_BYTES        16
#define JOYEER_UI_TITLEBAR_INSETS_BYTES  12
#define JOYEER_UI_EVENT_BYTES            32
#define JOYEER_UI_QUAD_BYTES         96
#define JOYEER_UI_SHADOW_BYTES       64
#define JOYEER_UI_MONO_SPRITE_BYTES  64
#define JOYEER_UI_POLY_SPRITE_BYTES  64
#define JOYEER_UI_DRAW_BATCH_BYTES   12
#define JOYEER_UI_BATCH_SHADOW       0u
#define JOYEER_UI_BATCH_QUAD         1u
#define JOYEER_UI_BATCH_MONO         2u
#define JOYEER_UI_BATCH_POLY         3u
#define JOYEER_UI_TEXT_METRICS_BYTES 16
#define JOYEER_UI_SHAPED_GLYPH_BYTES 24
#define JOYEER_UI_GLYPH_INFO_BYTES   16

#define JOYEER_UI_ATLAS_FORMAT_R8    1u
#define JOYEER_UI_ATLAS_FORMAT_BGRA8 2u

#define JOYEER_UI_FONT_STYLE_NORMAL  0u
#define JOYEER_UI_FONT_STYLE_ITALIC  1u

#define JOYEER_UI_DIALOG_OPEN_FILE   0u
#define JOYEER_UI_DIALOG_OPEN_FILES  1u
#define JOYEER_UI_DIALOG_OPEN_FOLDER 2u
#define JOYEER_UI_DIALOG_SAVE_FILE   3u

#define JOYEER_UI_ALERT_INFO         0u
#define JOYEER_UI_ALERT_WARNING      1u
#define JOYEER_UI_ALERT_ERROR        2u

#define JOYEER_UI_ALERT_BUTTONS_OK        0u
#define JOYEER_UI_ALERT_BUTTONS_OK_CANCEL 1u
#define JOYEER_UI_ALERT_BUTTONS_YES_NO    2u

#define JOYEER_UI_ALERT_RESPONSE_OK     0
#define JOYEER_UI_ALERT_RESPONSE_CANCEL 1
#define JOYEER_UI_ALERT_RESPONSE_YES    2
#define JOYEER_UI_ALERT_RESPONSE_NO     3

int64_t joyeer_ui_window_create(
    const uint8_t* title_utf8, int64_t title_len,
    int32_t logical_width, int32_t logical_height,
    uint32_t flags);

void joyeer_ui_window_destroy(int64_t window);

int32_t joyeer_ui_window_metrics(int64_t window, uint8_t* out_metrics_20b);

// Writes 16 bytes LE: f32 top, f32 right, f32 bottom, f32 left (logical pixels).
int32_t joyeer_ui_window_safe_area(int64_t window, uint8_t* out_insets_16b);

// Writes 12 bytes LE: f32 height, f32 left_inset, f32 right_inset (logical pixels).
// Returns platform defaults for a custom titlebar window (without needing a handle).
int32_t joyeer_ui_default_titlebar_insets(uint8_t* out_insets_12b);

// Writes 12 bytes LE: f32 height, f32 left_inset, f32 right_inset (logical pixels).
// Returns 0,0,0 when JOYEER_UI_WINDOW_CUSTOM_TITLEBAR is not set or on mobile.
int32_t joyeer_ui_window_titlebar_insets(int64_t window, uint8_t* out_insets_12b);

// Begins an OS-managed window drag for the active left-mouse press (custom titlebar).
int32_t joyeer_ui_window_begin_drag(int64_t window);

// Toggles window zoom / maximize state (custom titlebar double-click or maximize button).
int32_t joyeer_ui_window_toggle_maximize(int64_t window);

// Minimizes the window (custom titlebar minimize button).
int32_t joyeer_ui_window_minimize(int64_t window);

// Returns 1 if the window is currently maximized/zoomed, 0 otherwise, or < 0 on error.
int32_t joyeer_ui_window_is_maximized(int64_t window);

int32_t joyeer_ui_window_wait_events(int64_t window, int32_t timeout_ms);

int32_t joyeer_ui_window_poll_event(int64_t window, uint8_t* out_event_32b);

int32_t joyeer_ui_window_wake_up(int64_t window);

// Thread-safe async task completion notification: enqueues `task_id` (> 0) and wakes the UI thread.
int32_t joyeer_ui_window_complete_task(int64_t window, int64_t task_id);

// Pops the next completed task ID (> 0), or returns 0 if none are ready, or < 0 on invalid handle.
int64_t joyeer_ui_window_poll_completed_task(int64_t window);

// Monotonic clock in nanoseconds for 120fps transition timing.
uint64_t joyeer_ui_monotonic_ns(void);

// Position the native IME candidate window at the given logical rectangle.
int32_t joyeer_ui_window_set_ime_rect(
    int64_t window, float x, float y, float width, float height);

// Read the latest IME UTF-8 text (kind: 0 = preedit, 1 = commit).
// Returns required byte length (>= 0). If <= out_cap, copies bytes into out_utf8.
int32_t joyeer_ui_window_ime_text(
    int64_t window, uint32_t kind, uint8_t* out_utf8, int32_t out_cap);

// Set the mouse cursor shape for the window (0 = default, 1 = pointer, 2 = I-beam).
int32_t joyeer_ui_window_set_cursor(int64_t window, uint32_t cursor_kind);

// Read UTF-8 text from the system clipboard. Returns required byte length (>= 0).
int32_t joyeer_ui_clipboard_read(uint8_t* out_utf8, int32_t out_cap);

// Write UTF-8 text to the system clipboard.
int32_t joyeer_ui_clipboard_write(const uint8_t* text_utf8, int64_t text_len);

// Open an HTTP/HTTPS URL in the system default browser.
int32_t joyeer_ui_open_url(const uint8_t* url_utf8, int64_t url_len);

// Show a native OS file/folder/save dialog (modal on the main thread).
// `filters_utf8` encodes optional filter lines: "<name>\t<ext1>,<ext2>\n...".
// Returns: >0 total UTF-8 byte length of NUL-separated selected path(s)
// (copied to out_utf8 if <= out_cap, otherwise cached for joyeer_ui_dialog_read_result),
// 0 if cancelled, or <0 JOYEER_UI_ERR_* on error.
int32_t joyeer_ui_dialog_file(
    uint32_t kind,
    const uint8_t* title_utf8, int64_t title_len,
    const uint8_t* default_path_utf8, int64_t default_path_len,
    const uint8_t* default_name_utf8, int64_t default_name_len,
    const uint8_t* filters_utf8, int64_t filters_len,
    uint8_t* out_utf8, int32_t out_cap);

// Read cached UTF-8 path bytes from the last joyeer_ui_dialog_file() call when
// its return value exceeded out_cap. Frees the cached buffer once copied.
int32_t joyeer_ui_dialog_read_result(uint8_t* out_utf8, int32_t out_cap);

// Show a native OS alert / confirmation dialog (modal on the main thread).
// Returns JOYEER_UI_ALERT_RESPONSE_* (>= 0), or <0 JOYEER_UI_ERR_* on error.
int32_t joyeer_ui_dialog_alert(
    uint32_t level,
    uint32_t buttons,
    const uint8_t* title_utf8, int64_t title_len,
    const uint8_t* message_utf8, int64_t message_len);

int32_t joyeer_ui_atlas_create(
    int64_t window, uint32_t atlas_id,
    uint32_t width, uint32_t height, uint32_t format);

int32_t joyeer_ui_atlas_upload(
    int64_t window, uint32_t atlas_id,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    const uint8_t* pixels, int64_t pixels_len);

int32_t joyeer_ui_frame_submit(
    int64_t window,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count);

int32_t joyeer_ui_frame_submit_batched(
    int64_t window,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count,
    const uint8_t* batches, int64_t batch_count);

float joyeer_ui_bits_to_f32(uint32_t bits);

int64_t joyeer_ui_text_create(void);
void joyeer_ui_text_destroy(int64_t engine);

int32_t joyeer_ui_text_resolve_font(
    int64_t engine,
    const uint8_t* family_utf8, int64_t family_len,
    uint32_t weight, uint32_t style);

// Load a TrueType/OpenType (.ttf/.otf) font from an in-memory buffer and register it
// under `family_utf8` (or the font's embedded family name if `family_len == 0`).
int32_t joyeer_ui_text_load_font_bytes(
    int64_t engine,
    const uint8_t* family_utf8, int64_t family_len,
    const uint8_t* font_bytes, int64_t font_len,
    uint32_t weight, uint32_t style);

// Load a TrueType/OpenType (.ttf/.otf) font from a UTF-8 filesystem path and register it
// under `family_utf8` (or the font's embedded family name if `family_len == 0`).
int32_t joyeer_ui_text_load_font_file(
    int64_t engine,
    const uint8_t* family_utf8, int64_t family_len,
    const uint8_t* path_utf8, int64_t path_len,
    uint32_t weight, uint32_t style);

// Load the built-in Lucide icon font and register it under `family_utf8` (default "lucide").
int32_t joyeer_ui_text_load_builtin_lucide(
    int64_t engine,
    const uint8_t* family_utf8, int64_t family_len);

extern const uint8_t joyeer_ui_embedded_lucide_ttf[];
extern const int64_t joyeer_ui_embedded_lucide_ttf_len;

int32_t joyeer_ui_text_shape_line(
    int64_t engine,
    int32_t font_id, float font_size_px, float dpi_scale,
    const uint8_t* text_utf8, int64_t text_len,
    uint8_t* out_metrics_16b,
    uint8_t* out_glyphs, int32_t max_glyphs);

int32_t joyeer_ui_text_rasterize_glyph(
    int64_t engine,
    uint32_t font_face_id, uint32_t glyph_id,
    float font_size_px, float dpi_scale,
    uint8_t* out_info_16b,
    uint8_t* out_pixels, int32_t out_pixels_cap);

#ifdef _WIN32

#define JOYEER_UI_EVENT_QUEUE_CAP 1024

typedef struct JoyeerUiEventRecord {
    uint32_t kind;
    uint8_t bytes[JOYEER_UI_EVENT_BYTES];
} JoyeerUiEventRecord;

typedef struct JoyeerUiRendererWindow {
    void* color_view_storage;
    uint32_t color_view_id;
    uint32_t width;
    uint32_t height;
} JoyeerUiRendererWindow;

typedef struct JoyeerUiWindow {
    uint32_t slot_index;
    uint32_t generation;
    HWND hwnd;
    uint32_t flags;
    uint32_t logical_width;
    uint32_t logical_height;
    uint32_t physical_width;
    uint32_t physical_height;
    float dpi_scale;
    float titlebar_height;
    float titlebar_left_inset;
    float titlebar_right_inset;
    uint16_t pending_high_surrogate;
    uint32_t cursor_kind;
    bool swapchain_dirty;
    bool mouse_tracked;

    JoyeerUiEventRecord events[JOYEER_UI_EVENT_QUEUE_CAP];
    uint32_t event_head;
    uint32_t event_count;

    IDXGISwapChain* swapchain;
    ID3D11RenderTargetView* rtv;
    uint32_t swapchain_width;
    uint32_t swapchain_height;
    JoyeerUiRendererWindow renderer;
} JoyeerUiWindow;

// Internal Win32 <-> sokol_gfx bridge.
JoyeerUiWindow* joyeer_ui_internal_lookup_window(int64_t handle);
bool joyeer_ui_internal_resize_swapchain(JoyeerUiWindow* win, uint32_t width, uint32_t height);
bool joyeer_ui_internal_renderer_acquire(ID3D11Device* device, ID3D11DeviceContext* context);
void joyeer_ui_internal_renderer_release(void);
bool joyeer_ui_internal_renderer_window_attach(JoyeerUiWindow* win);
void joyeer_ui_internal_renderer_window_detach(JoyeerUiWindow* win);
int32_t joyeer_ui_internal_atlas_create(
    uint32_t atlas_id, uint32_t width, uint32_t height, uint32_t format);
int32_t joyeer_ui_internal_atlas_upload(
    uint32_t atlas_id,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    const uint8_t* pixels, int64_t pixels_len);
int32_t joyeer_ui_internal_renderer_submit(
    JoyeerUiWindow* win,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count,
    const uint8_t* batches, int64_t batch_count);

#endif /* _WIN32 */

#ifdef __APPLE__

#define JOYEER_UI_EVENT_QUEUE_CAP 1024
#define JOYEER_UI_TASK_QUEUE_CAP  256

typedef struct JoyeerUiEventRecord {
    uint32_t kind;
    uint8_t bytes[JOYEER_UI_EVENT_BYTES];
} JoyeerUiEventRecord;

typedef struct JoyeerUiAppleWindow {
    uint32_t slot_index;
    uint32_t generation;
    uint32_t flags;
    uint32_t logical_width;
    uint32_t logical_height;
    uint32_t physical_width;
    uint32_t physical_height;
    float dpi_scale;
    float safe_top;
    float safe_right;
    float safe_bottom;
    float safe_left;
    float titlebar_height;
    float titlebar_left_inset;
    float titlebar_right_inset;
    void* last_mouse_down_event; /* NSEvent* (retained, macOS only) */
    bool backgrounded;
    bool closed;

    void* native_window;     /* NSWindow* on macOS, UIWindow* on iOS */
    void* native_view;       /* NSView* on macOS, UIView* on iOS */
    void* metal_layer;       /* CAMetalLayer* (retained) */
    void* offscreen_texture; /* id<MTLTexture> for hidden/headless windows */
    uint32_t offscreen_width;
    uint32_t offscreen_height;

    JoyeerUiEventRecord events[JOYEER_UI_EVENT_QUEUE_CAP];
    uint32_t event_head;
    uint32_t event_count;
    bool wake_pending;

    int64_t completed_tasks[JOYEER_UI_TASK_QUEUE_CAP];
    uint32_t task_head;
    uint32_t task_count;

    float ime_x;
    float ime_y;
    float ime_w;
    float ime_h;
    uint8_t ime_preedit[JOYEER_UI_IME_BUF_CAP];
    uint32_t ime_preedit_len;
    uint32_t ime_preedit_cursor;
    uint8_t ime_commits[JOYEER_UI_IME_COMMIT_QUEUE_CAP][JOYEER_UI_IME_BUF_CAP];
    uint32_t ime_commit_lens[JOYEER_UI_IME_COMMIT_QUEUE_CAP];
    uint32_t ime_commit_head;
    uint32_t ime_commit_count;
    uint32_t cursor_kind;
} JoyeerUiAppleWindow;

/* Shared macOS + iOS Metal renderer bridge (ui_sokol_metal.m). */
bool joyeer_ui_internal_metal_acquire(void);
void joyeer_ui_internal_metal_release(void);
void* joyeer_ui_internal_metal_device(void);
bool joyeer_ui_internal_metal_window_attach(JoyeerUiAppleWindow* win);
void joyeer_ui_internal_metal_window_detach(JoyeerUiAppleWindow* win);
int32_t joyeer_ui_internal_atlas_create(
    uint32_t atlas_id, uint32_t width, uint32_t height, uint32_t format);
int32_t joyeer_ui_internal_atlas_upload(
    uint32_t atlas_id,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    const uint8_t* pixels, int64_t pixels_len);
int32_t joyeer_ui_internal_metal_submit(
    JoyeerUiAppleWindow* win,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count,
    const uint8_t* batches, int64_t batch_count);

#endif /* __APPLE__ */

#ifdef __cplusplus
}
#endif

#endif /* JOYEER_UI_NATIVE_H */
