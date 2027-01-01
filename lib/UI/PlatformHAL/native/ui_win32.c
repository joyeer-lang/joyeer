#ifdef _WIN32

#include "ui_native.h"

#include <math.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <stdlib.h>
#include <string.h>
#include <windowsx.h>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

static const GUID JOYEER_CLSID_FileOpenDialog =
    { 0xdc1c5a9c, 0xe88a, 0x4dde, { 0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7 } };
static const GUID JOYEER_IID_IFileOpenDialog =
    { 0xd57c7288, 0xd4ad, 0x4768, { 0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60 } };
static const GUID JOYEER_CLSID_FileSaveDialog =
    { 0xc0b4e2f3, 0xba21, 0x4773, { 0x8d, 0xba, 0x33, 0x5e, 0xc9, 0x46, 0xeb, 0x8b } };
static const GUID JOYEER_IID_IFileSaveDialog =
    { 0x84bccd23, 0x5fde, 0x4cdb, { 0xae, 0xa4, 0xaf, 0x64, 0xb8, 0x3d, 0x78, 0xab } };
static const GUID JOYEER_IID_IShellItem =
    { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } };

static const GUID JOYEER_IID_IDXGIDevice =
    { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } };
static const GUID JOYEER_IID_IDXGIFactory =
    { 0x7b7166ec, 0x21c7, 0x44ae, { 0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69 } };
static const GUID JOYEER_IID_ID3D11Texture2D =
    { 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c } };

#define JOYEER_UI_MAX_WINDOWS    64u
#define JOYEER_UI_TASK_QUEUE_CAP 256u
#define JOYEER_WM_WAKE_UP        (WM_APP + 1)
#define JOYEER_UI_WIN32_TITLEBAR_HEIGHT     40.0f
#define JOYEER_UI_WIN32_CAPTION_RIGHT_INSET 138.0f

typedef BOOL(WINAPI* JoyeerSetProcessDpiAwarenessContextFn)(DPI_AWARENESS_CONTEXT);
typedef UINT(WINAPI* JoyeerGetDpiForWindowFn)(HWND);
typedef BOOL(WINAPI* JoyeerAdjustWindowRectExForDpiFn)(LPRECT, DWORD, BOOL, DWORD, UINT);

typedef struct JoyeerDwmMargins {
    int cxLeftWidth;
    int cxRightWidth;
    int cyTopHeight;
    int cyBottomHeight;
} JoyeerDwmMargins;

typedef HRESULT(WINAPI* JoyeerDwmExtendFrameIntoClientAreaFn)(HWND, const JoyeerDwmMargins*);

static void extend_dwm_frame(HWND hwnd) {
    static bool resolved = false;
    static JoyeerDwmExtendFrameIntoClientAreaFn fn = NULL;
    if (!resolved) {
        resolved = true;
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm) {
            fn = (JoyeerDwmExtendFrameIntoClientAreaFn)GetProcAddress(
                dwm, "DwmExtendFrameIntoClientArea");
        }
    }
    if (fn) {
        JoyeerDwmMargins m = { 0, 0, 1, 0 };
        fn(hwnd, &m);
    }
}

typedef struct JoyeerUiSlot {
    uint32_t generation;
    bool occupied;
    HWND hwnd;
    volatile LONG wake_pending;
    JoyeerUiWindow* window;
    int64_t completed_tasks[JOYEER_UI_TASK_QUEUE_CAP];
    uint32_t completed_head;
    uint32_t completed_count;
} JoyeerUiSlot;

static SRWLOCK g_table_lock = SRWLOCK_INIT;
static JoyeerUiSlot g_slots[JOYEER_UI_MAX_WINDOWS];
static bool g_class_registered = false;
static LARGE_INTEGER g_qpc_freq;
static bool g_qpc_initialized = false;

static ID3D11Device* g_d3d_device = NULL;
static ID3D11DeviceContext* g_d3d_context = NULL;
static IDXGIFactory* g_dxgi_factory = NULL;
static bool g_d3d_is_warp = false;
static uint32_t g_d3d_refcount = 0;

static const wchar_t* const JOYEER_UI_CLASS_NAME = L"JoyeerUIWindowClass";

static void write_u32_le(uint8_t* dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_u64_le(uint8_t* dst, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        dst[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static void write_f32_le(uint8_t* dst, float v) {
    uint32_t bits = 0;
    memcpy(&bits, &v, sizeof(bits));
    write_u32_le(dst, bits);
}

float joyeer_ui_bits_to_f32(uint32_t bits) {
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static uint64_t monotonic_ns(void) {
    if (!g_qpc_initialized) {
        QueryPerformanceFrequency(&g_qpc_freq);
        g_qpc_initialized = true;
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (g_qpc_freq.QuadPart <= 0) {
        return 0;
    }
    uint64_t sec = (uint64_t)now.QuadPart / (uint64_t)g_qpc_freq.QuadPart;
    uint64_t rem = (uint64_t)now.QuadPart % (uint64_t)g_qpc_freq.QuadPart;
    return sec * 1000000000ull + (rem * 1000000000ull) / (uint64_t)g_qpc_freq.QuadPart;
}

static void init_dpi_awareness(void) {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    JoyeerSetProcessDpiAwarenessContextFn set_ctx =
        (JoyeerSetProcessDpiAwarenessContextFn)(void*)GetProcAddress(
            user32, "SetProcessDpiAwarenessContext");
    if (set_ctx) {
        set_ctx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
}

static UINT query_window_dpi(HWND hwnd) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        JoyeerGetDpiForWindowFn get_dpi =
            (JoyeerGetDpiForWindowFn)(void*)GetProcAddress(user32, "GetDpiForWindow");
        if (get_dpi) {
            UINT dpi = get_dpi(hwnd);
            if (dpi >= 48u && dpi <= 960u) {
                return dpi;
            }
        }
    }
    return 96u;
}

static void adjust_rect_for_dpi(RECT* rect, DWORD style, DWORD ex_style, UINT dpi) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        JoyeerAdjustWindowRectExForDpiFn adjust =
            (JoyeerAdjustWindowRectExForDpiFn)(void*)GetProcAddress(
                user32, "AdjustWindowRectExForDpi");
        if (adjust && adjust(rect, style, FALSE, ex_style, dpi)) {
            return;
        }
    }
    AdjustWindowRectEx(rect, style, FALSE, ex_style);
}

static uint32_t current_modifiers(void) {
    uint32_t mods = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods |= JOYEER_UI_MOD_SHIFT;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= JOYEER_UI_MOD_CTRL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods |= JOYEER_UI_MOD_ALT;
    if (((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0) {
        mods |= JOYEER_UI_MOD_META;
    }
    return mods;
}

static void pack_event(
    uint8_t out[JOYEER_UI_EVENT_BYTES],
    uint32_t kind, uint32_t modifiers,
    float x, float y,
    uint32_t a, uint32_t b,
    uint64_t timestamp_ns) {
    write_u32_le(out + 0, kind);
    write_u32_le(out + 4, modifiers);
    write_f32_le(out + 8, x);
    write_f32_le(out + 12, y);
    write_u32_le(out + 16, a);
    write_u32_le(out + 20, b);
    write_u64_le(out + 24, timestamp_ns);
}

static void push_event(
    JoyeerUiWindow* win,
    uint32_t kind, uint32_t modifiers,
    float x, float y,
    uint32_t a, uint32_t b) {
    if (!win) return;
    uint64_t ts = monotonic_ns();

    // Coalesce consecutive MouseMove or Resized records in place.
    if (win->event_count > 0 &&
        (kind == JOYEER_UI_EVENT_MOUSE_MOVE || kind == JOYEER_UI_EVENT_RESIZED)) {
        uint32_t tail = (win->event_head + win->event_count - 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
        if (win->events[tail].kind == kind) {
            pack_event(win->events[tail].bytes, kind, modifiers, x, y, a, b, ts);
            return;
        }
    }

    if (win->event_count == JOYEER_UI_EVENT_QUEUE_CAP) {
        // Never drop CloseRequested on queue overflow.
        if (kind == JOYEER_UI_EVENT_CLOSE_REQUESTED) {
            uint32_t tail = (win->event_head + win->event_count - 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
            win->events[tail].kind = kind;
            pack_event(win->events[tail].bytes, kind, modifiers, x, y, a, b, ts);
            return;
        }
        if (win->events[win->event_head].kind == JOYEER_UI_EVENT_CLOSE_REQUESTED) {
            return;
        }
        win->event_head = (win->event_head + 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
        win->event_count--;
    }

    uint32_t slot = (win->event_head + win->event_count) % JOYEER_UI_EVENT_QUEUE_CAP;
    win->events[slot].kind = kind;
    pack_event(win->events[slot].bytes, kind, modifiers, x, y, a, b, ts);
    win->event_count++;
}

static void update_metrics_from_client(JoyeerUiWindow* win, uint32_t phys_w, uint32_t phys_h) {
    if (!win) return;
    win->physical_width = phys_w;
    win->physical_height = phys_h;
    float scale = win->dpi_scale > 0.0f ? win->dpi_scale : 1.0f;
    win->logical_width = phys_w == 0 ? 0u : (uint32_t)lroundf((float)phys_w / scale);
    win->logical_height = phys_h == 0 ? 0u : (uint32_t)lroundf((float)phys_h / scale);
}

static bool acquire_d3d_device(bool prefer_warp) {
    if (g_d3d_device) {
        g_d3d_refcount++;
        return true;
    }

    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
    };
    const D3D_DRIVER_TYPE order[2] = {
        prefer_warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
        D3D_DRIVER_TYPE_WARP,
    };
    int attempts = prefer_warp ? 1 : 2;
    HRESULT hr = E_FAIL;
    D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
    bool used_warp = false;

    for (int i = 0; i < attempts; ++i) {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        hr = D3D11CreateDevice(
            NULL,
            order[i],
            NULL,
            flags,
            levels,
            (UINT)(sizeof(levels) / sizeof(levels[0])),
            D3D11_SDK_VERSION,
            &g_d3d_device,
            &chosen,
            &g_d3d_context);
        if (SUCCEEDED(hr) && g_d3d_device && g_d3d_context) {
            used_warp = (order[i] == D3D_DRIVER_TYPE_WARP);
            break;
        }
        if (g_d3d_context) {
            g_d3d_context->lpVtbl->Release(g_d3d_context);
            g_d3d_context = NULL;
        }
        if (g_d3d_device) {
            g_d3d_device->lpVtbl->Release(g_d3d_device);
            g_d3d_device = NULL;
        }
    }

    if (FAILED(hr) || !g_d3d_device || !g_d3d_context) {
        return false;
    }

    IDXGIDevice* dxgi_device = NULL;
    IDXGIAdapter* adapter = NULL;
    hr = g_d3d_device->lpVtbl->QueryInterface(
        g_d3d_device, &JOYEER_IID_IDXGIDevice, (void**)&dxgi_device);
    if (SUCCEEDED(hr) && dxgi_device) {
        hr = dxgi_device->lpVtbl->GetAdapter(dxgi_device, &adapter);
        dxgi_device->lpVtbl->Release(dxgi_device);
    }
    if (SUCCEEDED(hr) && adapter) {
        hr = adapter->lpVtbl->GetParent(adapter, &JOYEER_IID_IDXGIFactory, (void**)&g_dxgi_factory);
        adapter->lpVtbl->Release(adapter);
    }
    if (FAILED(hr) || !g_dxgi_factory) {
        g_d3d_context->lpVtbl->Release(g_d3d_context);
        g_d3d_device->lpVtbl->Release(g_d3d_device);
        g_d3d_context = NULL;
        g_d3d_device = NULL;
        return false;
    }

    if (!joyeer_ui_internal_renderer_acquire(g_d3d_device, g_d3d_context)) {
        g_dxgi_factory->lpVtbl->Release(g_dxgi_factory);
        g_d3d_context->lpVtbl->Release(g_d3d_context);
        g_d3d_device->lpVtbl->Release(g_d3d_device);
        g_dxgi_factory = NULL;
        g_d3d_context = NULL;
        g_d3d_device = NULL;
        return false;
    }

    g_d3d_is_warp = used_warp;
    g_d3d_refcount = 1;
    return true;
}

static void release_d3d_device(void) {
    if (g_d3d_refcount == 0) return;
    g_d3d_refcount--;
    if (g_d3d_refcount > 0) return;

    joyeer_ui_internal_renderer_release();
    if (g_dxgi_factory) {
        g_dxgi_factory->lpVtbl->Release(g_dxgi_factory);
        g_dxgi_factory = NULL;
    }
    if (g_d3d_context) {
        g_d3d_context->lpVtbl->Release(g_d3d_context);
        g_d3d_context = NULL;
    }
    if (g_d3d_device) {
        g_d3d_device->lpVtbl->Release(g_d3d_device);
        g_d3d_device = NULL;
    }
    g_d3d_is_warp = false;
}

static bool create_window_rtv(JoyeerUiWindow* win) {
    ID3D11Texture2D* back_buffer = NULL;
    HRESULT hr = win->swapchain->lpVtbl->GetBuffer(
        win->swapchain, 0, &JOYEER_IID_ID3D11Texture2D, (void**)&back_buffer);
    if (FAILED(hr) || !back_buffer) return false;

    hr = g_d3d_device->lpVtbl->CreateRenderTargetView(
        g_d3d_device, (ID3D11Resource*)back_buffer, NULL, &win->rtv);
    back_buffer->lpVtbl->Release(back_buffer);
    if (FAILED(hr) || !win->rtv) {
        win->rtv = NULL;
        return false;
    }
    if (!joyeer_ui_internal_renderer_window_attach(win)) {
        win->rtv->lpVtbl->Release(win->rtv);
        win->rtv = NULL;
        return false;
    }
    return true;
}

static bool create_window_swapchain(JoyeerUiWindow* win) {
    uint32_t w = win->physical_width > 0 ? win->physical_width : 1u;
    uint32_t h = win->physical_height > 0 ? win->physical_height : 1u;

    DXGI_SWAP_CHAIN_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.BufferDesc.Width = w;
    desc.BufferDesc.Height = h;
    desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.OutputWindow = win->hwnd;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = 0;

    HRESULT hr = g_dxgi_factory->lpVtbl->CreateSwapChain(
        g_dxgi_factory, (IUnknown*)g_d3d_device, &desc, &win->swapchain);
    if (FAILED(hr) || !win->swapchain) {
        desc.BufferCount = 1;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = g_dxgi_factory->lpVtbl->CreateSwapChain(
            g_dxgi_factory, (IUnknown*)g_d3d_device, &desc, &win->swapchain);
    }
    if (FAILED(hr) || !win->swapchain) {
        win->swapchain = NULL;
        return false;
    }

    g_dxgi_factory->lpVtbl->MakeWindowAssociation(
        g_dxgi_factory, win->hwnd, DXGI_MWA_NO_ALT_ENTER);

    win->swapchain_width = w;
    win->swapchain_height = h;
    win->swapchain_dirty = false;
    return create_window_rtv(win);
}

bool joyeer_ui_internal_resize_swapchain(JoyeerUiWindow* win, uint32_t width, uint32_t height) {
    if (!win || !win->swapchain || !g_d3d_device || !g_d3d_context) return false;
    if (width == 0 || height == 0) return true;
    if (!win->swapchain_dirty && win->swapchain_width == width && win->swapchain_height == height && win->rtv) {
        return true;
    }

    joyeer_ui_internal_renderer_window_detach(win);
    g_d3d_context->lpVtbl->OMSetRenderTargets(g_d3d_context, 0, NULL, NULL);
    if (win->rtv) {
        win->rtv->lpVtbl->Release(win->rtv);
        win->rtv = NULL;
    }

    HRESULT hr = win->swapchain->lpVtbl->ResizeBuffers(
        win->swapchain, 0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        return false;
    }

    win->swapchain_width = width;
    win->swapchain_height = height;
    win->swapchain_dirty = false;
    return create_window_rtv(win);
}

static bool g_win32_live_resizing = false;
static HWND g_win32_resize_hwnd = NULL;
static UINT g_win32_resize_ht = 0;
static POINT g_win32_resize_start_pt;
static RECT g_win32_resize_start_rect;
static bool g_win32_resized_this_pump = false;

static bool is_resize_hittest(WPARAM ht) {
    switch (ht) {
        case HTLEFT:
        case HTRIGHT:
        case HTTOP:
        case HTBOTTOM:
        case HTTOPLEFT:
        case HTTOPRIGHT:
        case HTBOTTOMLEFT:
        case HTBOTTOMRIGHT:
            return true;
        default:
            return false;
    }
}

static void apply_win32_live_resize(JoyeerUiWindow* win, HWND hwnd) {
    POINT pt;
    if (!GetCursorPos(&pt)) return;
    int dx = pt.x - g_win32_resize_start_pt.x;
    int dy = pt.y - g_win32_resize_start_pt.y;
    RECT r = g_win32_resize_start_rect;
    float scale = (win && win->dpi_scale > 0.0f) ? win->dpi_scale : 1.0f;
    int min_w = (int)(260.0f * scale);
    int min_h = (int)(200.0f * scale);

    switch (g_win32_resize_ht) {
        case HTRIGHT:
        case HTTOPRIGHT:
        case HTBOTTOMRIGHT:
            r.right += dx;
            if (r.right - r.left < min_w) r.right = r.left + min_w;
            break;
        case HTLEFT:
        case HTTOPLEFT:
        case HTBOTTOMLEFT:
            r.left += dx;
            if (r.right - r.left < min_w) r.left = r.right - min_w;
            break;
        default:
            break;
    }
    switch (g_win32_resize_ht) {
        case HTBOTTOM:
        case HTBOTTOMLEFT:
        case HTBOTTOMRIGHT:
            r.bottom += dy;
            if (r.bottom - r.top < min_h) r.bottom = r.top + min_h;
            break;
        case HTTOP:
        case HTTOPLEFT:
        case HTTOPRIGHT:
            r.top += dy;
            if (r.bottom - r.top < min_h) r.top = r.bottom - min_h;
            break;
        default:
            break;
    }

    SetWindowPos(
        hwnd, NULL,
        r.left, r.top,
        r.right - r.left, r.bottom - r.top,
        SWP_NOZORDER | SWP_NOACTIVATE);
    g_win32_resized_this_pump = true;
}

static LPCWSTR win32_cursor_id(uint32_t cursor_kind) {
    if (cursor_kind == JOYEER_UI_CURSOR_POINTER) return IDC_HAND;
    if (cursor_kind == JOYEER_UI_CURSOR_IBEAM) return IDC_IBEAM;
    if (cursor_kind == JOYEER_UI_CURSOR_COL_RESIZE) return IDC_SIZEWE;
    return IDC_ARROW;
}

static LRESULT CALLBACK joyeer_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    JoyeerUiWindow* win = (JoyeerUiWindow*)(LONG_PTR)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lparam;
            if (cs && cs->lpCreateParams) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            }
            return DefWindowProcW(hwnd, msg, wparam, lparam);
        }
        case WM_NCCALCSIZE: {
            if (wparam == TRUE && win && (win->flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
                NCCALCSIZE_PARAMS* params = (NCCALCSIZE_PARAMS*)lparam;
                int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                if (IsZoomed(hwnd)) {
                    params->rgrc[0].top += fy;
                    params->rgrc[0].left += fx;
                    params->rgrc[0].right -= fx;
                    params->rgrc[0].bottom -= fy;
                } else {
                    params->rgrc[0].left += fx;
                    params->rgrc[0].right -= fx;
                    params->rgrc[0].bottom -= fy;
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST: {
            if (win && (win->flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
                LRESULT defHit = DefWindowProcW(hwnd, msg, wparam, lparam);
                if (defHit == HTCLIENT && (win->flags & JOYEER_UI_WINDOW_RESIZABLE) != 0 && !IsZoomed(hwnd)) {
                    RECT wr;
                    if (GetWindowRect(hwnd, &wr)) {
                        POINT pt = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
                        int border = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                        if (border < 6) border = 6;
                        if (pt.y < wr.top + border) {
                            if (pt.x < wr.left + border * 2) return HTTOPLEFT;
                            if (pt.x >= wr.right - border * 2) return HTTOPRIGHT;
                            return HTTOP;
                        }
                    }
                }
                return defHit;
            }
            break;
        }
        case WM_SETCURSOR:
            if (win && LOWORD(lparam) == HTCLIENT) {
                SetCursor(LoadCursorW(NULL, win32_cursor_id(win->cursor_kind)));
                return TRUE;
            }
            break;
        case WM_CLOSE:
            if (win) {
                push_event(win, JOYEER_UI_EVENT_CLOSE_REQUESTED, 0, 0.0f, 0.0f, 0, 0);
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            if (win) {
                uint32_t pw = (uint32_t)LOWORD(lparam);
                uint32_t ph = (uint32_t)HIWORD(lparam);
                update_metrics_from_client(win, pw, ph);
                win->swapchain_dirty = true;
                push_event(win, JOYEER_UI_EVENT_RESIZED, 0, 0.0f, 0.0f, pw, ph);
                return 0;
            }
            break;
        case WM_DPICHANGED:
            if (win) {
                UINT dpi = HIWORD(wparam);
                if (dpi < 48u || dpi > 960u) dpi = 96u;
                win->dpi_scale = (float)dpi / 96.0f;
                const RECT* suggested = (const RECT*)lparam;
                if (suggested) {
                    SetWindowPos(
                        hwnd, NULL,
                        suggested->left, suggested->top,
                        suggested->right - suggested->left,
                        suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE);
                }
                RECT rc;
                if (GetClientRect(hwnd, &rc)) {
                    update_metrics_from_client(
                        win,
                        (uint32_t)(rc.right > rc.left ? rc.right - rc.left : 0),
                        (uint32_t)(rc.bottom > rc.top ? rc.bottom - rc.top : 0));
                    win->swapchain_dirty = true;
                }
                push_event(win, JOYEER_UI_EVENT_DPI_CHANGED, 0, win->dpi_scale, 0.0f,
                           win->physical_width, win->physical_height);
                return 0;
            }
            break;
        case WM_NCLBUTTONDOWN:
            if (win && (win->flags & JOYEER_UI_WINDOW_RESIZABLE) != 0 &&
                !IsZoomed(hwnd) && is_resize_hittest(wparam)) {
                g_win32_live_resizing = true;
                g_win32_resize_hwnd = hwnd;
                g_win32_resize_ht = (UINT)wparam;
                GetCursorPos(&g_win32_resize_start_pt);
                GetWindowRect(hwnd, &g_win32_resize_start_rect);
                SetCapture(hwnd);
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (g_win32_live_resizing && g_win32_resize_hwnd == hwnd) {
                g_win32_live_resizing = false;
                g_win32_resize_hwnd = NULL;
                g_win32_resize_ht = 0;
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            if (g_win32_live_resizing && g_win32_resize_hwnd == hwnd) {
                apply_win32_live_resize(win, hwnd);
                return 0;
            }
            if (win) {
                if (!win->mouse_tracked) {
                    TRACKMOUSEEVENT tme;
                    memset(&tme, 0, sizeof(tme));
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    if (TrackMouseEvent(&tme)) {
                        win->mouse_tracked = true;
                    }
                }
                float scale = win->dpi_scale > 0.0f ? win->dpi_scale : 1.0f;
                float x = (float)GET_X_LPARAM(lparam) / scale;
                float y = (float)GET_Y_LPARAM(lparam) / scale;
                push_event(win, JOYEER_UI_EVENT_MOUSE_MOVE, current_modifiers(), x, y, 0, 0);
                return 0;
            }
            break;
        case WM_MOUSELEAVE:
            if (win) {
                win->mouse_tracked = false;
                push_event(win, JOYEER_UI_EVENT_MOUSE_MOVE, current_modifiers(), -1.0f, -1.0f, 0, 0);
                return 0;
            }
            break;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (win) {
                SetCapture(hwnd);
                float scale = win->dpi_scale > 0.0f ? win->dpi_scale : 1.0f;
                float x = (float)GET_X_LPARAM(lparam) / scale;
                float y = (float)GET_Y_LPARAM(lparam) / scale;
                uint32_t btn = msg == WM_LBUTTONDOWN ? JOYEER_UI_MOUSE_LEFT
                    : (msg == WM_RBUTTONDOWN ? JOYEER_UI_MOUSE_RIGHT : JOYEER_UI_MOUSE_MIDDLE);
                push_event(win, JOYEER_UI_EVENT_MOUSE_DOWN, current_modifiers(), x, y, btn, 0);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (g_win32_live_resizing && g_win32_resize_hwnd == hwnd) {
                g_win32_live_resizing = false;
                g_win32_resize_hwnd = NULL;
                g_win32_resize_ht = 0;
                if (GetCapture() == hwnd) ReleaseCapture();
                return 0;
            }
            // fall through to normal button up handling
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
            if (win) {
                if (GetCapture() == hwnd) ReleaseCapture();
                float scale = win->dpi_scale > 0.0f ? win->dpi_scale : 1.0f;
                float x = (float)GET_X_LPARAM(lparam) / scale;
                float y = (float)GET_Y_LPARAM(lparam) / scale;
                uint32_t btn = msg == WM_LBUTTONUP ? JOYEER_UI_MOUSE_LEFT
                    : (msg == WM_RBUTTONUP ? JOYEER_UI_MOUSE_RIGHT : JOYEER_UI_MOUSE_MIDDLE);
                push_event(win, JOYEER_UI_EVENT_MOUSE_UP, current_modifiers(), x, y, btn, 0);
                return 0;
            }
            break;
        case WM_MOUSEWHEEL:
            if (win) {
                float scale = win->dpi_scale > 0.0f ? win->dpi_scale : 1.0f;
                POINT pt;
                pt.x = GET_X_LPARAM(lparam);
                pt.y = GET_Y_LPARAM(lparam);
                RECT rc;
                if (ScreenToClient(hwnd, &pt) && GetClientRect(hwnd, &rc) &&
                    pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom) {
                    push_event(win, JOYEER_UI_EVENT_MOUSE_MOVE, current_modifiers(),
                               (float)pt.x / scale, (float)pt.y / scale, 0, 0);
                }
                float dy = (float)GET_WHEEL_DELTA_WPARAM(wparam) / (float)WHEEL_DELTA;
                push_event(win, JOYEER_UI_EVENT_MOUSE_WHEEL, current_modifiers(), 0.0f, dy, 0, 0);
                return 0;
            }
            break;
        case WM_MOUSEHWHEEL:
            if (win) {
                float dx = (float)GET_WHEEL_DELTA_WPARAM(wparam) / (float)WHEEL_DELTA;
                push_event(win, JOYEER_UI_EVENT_MOUSE_WHEEL, current_modifiers(), dx, 0.0f, 0, 0);
                return 0;
            }
            break;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (win) {
                uint32_t is_repeat = ((lparam & (1 << 30)) != 0) ? 1u : 0u;
                push_event(win, JOYEER_UI_EVENT_KEY_DOWN, current_modifiers(),
                           0.0f, 0.0f, (uint32_t)wparam, is_repeat);
                if (msg == WM_KEYDOWN) return 0;
            }
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (win) {
                push_event(win, JOYEER_UI_EVENT_KEY_UP, current_modifiers(),
                           0.0f, 0.0f, (uint32_t)wparam, 0);
                if (msg == WM_KEYUP) return 0;
            }
            break;
        case WM_CHAR:
            if (win) {
                uint32_t unit = (uint32_t)wparam;
                if (unit >= 0xD800u && unit <= 0xDBFFu) {
                    win->pending_high_surrogate = (uint16_t)unit;
                    return 0;
                }
                uint32_t codepoint = unit;
                if (unit >= 0xDC00u && unit <= 0xDFFFu) {
                    if (win->pending_high_surrogate != 0) {
                        codepoint = 0x10000u
                            + (((uint32_t)win->pending_high_surrogate - 0xD800u) << 10)
                            + (unit - 0xDC00u);
                        win->pending_high_surrogate = 0;
                    } else {
                        return 0;
                    }
                } else {
                    win->pending_high_surrogate = 0;
                }
                if (codepoint >= 0x20u && codepoint != 0x7Fu) {
                    push_event(win, JOYEER_UI_EVENT_TEXT_INPUT, current_modifiers(),
                               0.0f, 0.0f, codepoint, 0);
                }
                return 0;
            }
            break;
        case WM_SETFOCUS:
            if (win) {
                push_event(win, JOYEER_UI_EVENT_FOCUS_CHANGED, 0, 0.0f, 0.0f, 0, 1u);
                return 0;
            }
            break;
        case WM_KILLFOCUS:
            if (win) {
                push_event(win, JOYEER_UI_EVENT_FOCUS_CHANGED, 0, 0.0f, 0.0f, 0, 0u);
                return 0;
            }
            break;
        case JOYEER_WM_WAKE_UP:
            if (win) {
                AcquireSRWLockShared(&g_table_lock);
                if (win->slot_index < JOYEER_UI_MAX_WINDOWS &&
                    g_slots[win->slot_index].occupied &&
                    g_slots[win->slot_index].generation == win->generation) {
                    InterlockedExchange(&g_slots[win->slot_index].wake_pending, 0);
                }
                ReleaseSRWLockShared(&g_table_lock);
                push_event(win, JOYEER_UI_EVENT_WAKE_UP, 0, 0.0f, 0.0f, 0, 0);
                return 0;
            }
            break;
        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static bool ensure_window_class(void) {
    if (g_class_registered) return true;
    init_dpi_awareness();
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = joyeer_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = JOYEER_UI_CLASS_NAME;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    g_class_registered = true;
    return true;
}

static wchar_t* utf8_to_utf16(const uint8_t* utf8, int64_t len) {
    if (!utf8 || len <= 0) {
        wchar_t* empty = (wchar_t*)calloc(1, sizeof(wchar_t));
        return empty;
    }
    if (len > 32768) len = 32768;
    int needed = MultiByteToWideChar(CP_UTF8, 0, (const char*)utf8, (int)len, NULL, 0);
    if (needed <= 0) {
        wchar_t* fallback = (wchar_t*)calloc(1, sizeof(wchar_t));
        return fallback;
    }
    wchar_t* wide = (wchar_t*)calloc((size_t)needed + 1u, sizeof(wchar_t));
    if (!wide) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, (const char*)utf8, (int)len, wide, needed);
    wide[needed] = L'\0';
    return wide;
}

static bool decode_handle(int64_t handle, uint32_t* out_slot, uint32_t* out_gen) {
    if (handle <= 0) return false;
    uint64_t raw = (uint64_t)handle;
    uint32_t slot_plus_one = (uint32_t)(raw & 0xFFFFu);
    uint32_t gen = (uint32_t)(raw >> 16);
    if (slot_plus_one == 0 || slot_plus_one > JOYEER_UI_MAX_WINDOWS || gen == 0) {
        return false;
    }
    *out_slot = slot_plus_one - 1u;
    *out_gen = gen;
    return true;
}

static int64_t encode_handle(uint32_t slot, uint32_t gen) {
    return (int64_t)((((uint64_t)gen) << 16) | (uint64_t)(slot + 1u));
}

JoyeerUiWindow* joyeer_ui_internal_lookup_window(int64_t handle) {
    uint32_t slot = 0;
    uint32_t gen = 0;
    if (!decode_handle(handle, &slot, &gen)) return NULL;
    AcquireSRWLockShared(&g_table_lock);
    JoyeerUiWindow* win = NULL;
    if (g_slots[slot].occupied && g_slots[slot].generation == gen) {
        win = g_slots[slot].window;
    }
    ReleaseSRWLockShared(&g_table_lock);
    return win;
}

int64_t joyeer_ui_window_create(
    const uint8_t* title_utf8, int64_t title_len,
    int32_t logical_width, int32_t logical_height,
    uint32_t flags) {
    if (logical_width <= 0 || logical_height <= 0 || title_len < 0) {
        return 0;
    }
    if (!ensure_window_class()) {
        return 0;
    }

    uint32_t slot_index = JOYEER_UI_MAX_WINDOWS;
    uint32_t generation = 0;
    AcquireSRWLockExclusive(&g_table_lock);
    for (uint32_t i = 0; i < JOYEER_UI_MAX_WINDOWS; ++i) {
        if (!g_slots[i].occupied) {
            if (g_slots[i].generation == 0) g_slots[i].generation = 1u;
            g_slots[i].occupied = true;
            g_slots[i].hwnd = NULL;
            g_slots[i].wake_pending = 0;
            g_slots[i].window = NULL;
            g_slots[i].completed_head = 0;
            g_slots[i].completed_count = 0;
            slot_index = i;
            generation = g_slots[i].generation;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    if (slot_index >= JOYEER_UI_MAX_WINDOWS) {
        return 0;
    }

    JoyeerUiWindow* win = (JoyeerUiWindow*)calloc(1, sizeof(JoyeerUiWindow));
    if (!win) {
        AcquireSRWLockExclusive(&g_table_lock);
        g_slots[slot_index].occupied = false;
        ReleaseSRWLockExclusive(&g_table_lock);
        return 0;
    }
    win->slot_index = slot_index;
    win->generation = generation;
    win->flags = flags;
    win->dpi_scale = 1.0f;
    if ((flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
        win->titlebar_height = JOYEER_UI_WIN32_TITLEBAR_HEIGHT;
        win->titlebar_left_inset = 0.0f;
        win->titlebar_right_inset = JOYEER_UI_WIN32_CAPTION_RIGHT_INSET;
    }
    win->logical_width = (uint32_t)logical_width;
    win->logical_height = (uint32_t)logical_height;
    win->physical_width = (uint32_t)logical_width;
    win->physical_height = (uint32_t)logical_height;

    wchar_t* title_w = utf8_to_utf16(title_utf8, title_len);
    if (!title_w) {
        free(win);
        AcquireSRWLockExclusive(&g_table_lock);
        g_slots[slot_index].occupied = false;
        ReleaseSRWLockExclusive(&g_table_lock);
        return 0;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if ((flags & JOYEER_UI_WINDOW_RESIZABLE) != 0) {
        style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    }
    DWORD ex_style = WS_EX_APPWINDOW;

    RECT rc = { 0, 0, logical_width, logical_height };
    adjust_rect_for_dpi(&rc, style, ex_style, 96u);

    HWND hwnd = CreateWindowExW(
        ex_style,
        JOYEER_UI_CLASS_NAME,
        title_w,
        style,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        NULL, NULL,
        GetModuleHandleW(NULL),
        win);
    free(title_w);

    if (!hwnd) {
        free(win);
        AcquireSRWLockExclusive(&g_table_lock);
        g_slots[slot_index].occupied = false;
        ReleaseSRWLockExclusive(&g_table_lock);
        return 0;
    }
    win->hwnd = hwnd;

    UINT dpi = query_window_dpi(hwnd);
    win->dpi_scale = (float)dpi / 96.0f;
    if (dpi != 96u) {
        LONG scaled_w = (LONG)lroundf((float)logical_width * win->dpi_scale);
        LONG scaled_h = (LONG)lroundf((float)logical_height * win->dpi_scale);
        RECT scaled_rc = { 0, 0, scaled_w > 1 ? scaled_w : 1, scaled_h > 1 ? scaled_h : 1 };
        adjust_rect_for_dpi(&scaled_rc, style, ex_style, dpi);
        SetWindowPos(
            hwnd, NULL, 0, 0,
            scaled_rc.right - scaled_rc.left,
            scaled_rc.bottom - scaled_rc.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if ((flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
        extend_dwm_frame(hwnd);
        SetWindowPos(
            hwnd, NULL, 0, 0, 0, 0,
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RECT client;
    if (GetClientRect(hwnd, &client)) {
        update_metrics_from_client(
            win,
            (uint32_t)(client.right > client.left ? client.right - client.left : 1),
            (uint32_t)(client.bottom > client.top ? client.bottom - client.top : 1));
    }

    // Clear any creation-time WM_SIZE from the queue before returning.
    win->event_head = 0;
    win->event_count = 0;

    bool prefer_warp = (flags & JOYEER_UI_WINDOW_SOFTWARE_ADAPTER) != 0;
    if (!acquire_d3d_device(prefer_warp)) {
        DestroyWindow(hwnd);
        free(win);
        AcquireSRWLockExclusive(&g_table_lock);
        g_slots[slot_index].occupied = false;
        ReleaseSRWLockExclusive(&g_table_lock);
        return 0;
    }

    if (!create_window_swapchain(win)) {
        release_d3d_device();
        DestroyWindow(hwnd);
        free(win);
        AcquireSRWLockExclusive(&g_table_lock);
        g_slots[slot_index].occupied = false;
        ReleaseSRWLockExclusive(&g_table_lock);
        return 0;
    }

    AcquireSRWLockExclusive(&g_table_lock);
    g_slots[slot_index].hwnd = hwnd;
    g_slots[slot_index].window = win;
    ReleaseSRWLockExclusive(&g_table_lock);

    if ((flags & JOYEER_UI_WINDOW_HIDDEN) == 0) {
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
    }

    return encode_handle(slot_index, generation);
}

void joyeer_ui_window_destroy(int64_t handle) {
    uint32_t slot = 0;
    uint32_t gen = 0;
    if (!decode_handle(handle, &slot, &gen)) return;

    JoyeerUiWindow* win = NULL;
    AcquireSRWLockExclusive(&g_table_lock);
    if (g_slots[slot].occupied && g_slots[slot].generation == gen) {
        win = g_slots[slot].window;
        g_slots[slot].occupied = false;
        g_slots[slot].hwnd = NULL;
        g_slots[slot].window = NULL;
        g_slots[slot].wake_pending = 0;
        g_slots[slot].completed_head = 0;
        g_slots[slot].completed_count = 0;
        g_slots[slot].generation++;
        if (g_slots[slot].generation == 0) g_slots[slot].generation = 1u;
    }
    ReleaseSRWLockExclusive(&g_table_lock);

    if (!win) return;

    joyeer_ui_internal_renderer_window_detach(win);
    if (win->rtv) {
        win->rtv->lpVtbl->Release(win->rtv);
        win->rtv = NULL;
    }
    if (win->swapchain) {
        win->swapchain->lpVtbl->Release(win->swapchain);
        win->swapchain = NULL;
    }
    if (win->hwnd) {
        SetWindowLongPtrW(win->hwnd, GWLP_USERDATA, 0);
        DestroyWindow(win->hwnd);
        win->hwnd = NULL;
    }
    release_d3d_device();
    free(win);
}

int32_t joyeer_ui_window_metrics(int64_t handle, uint8_t* out_metrics_20b) {
    if (!out_metrics_20b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;

    write_u32_le(out_metrics_20b + 0, win->logical_width);
    write_u32_le(out_metrics_20b + 4, win->logical_height);
    write_u32_le(out_metrics_20b + 8, win->physical_width);
    write_u32_le(out_metrics_20b + 12, win->physical_height);
    write_f32_le(out_metrics_20b + 16, win->dpi_scale);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_safe_area(int64_t handle, uint8_t* out_insets_16b) {
    if (!out_insets_16b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    memset(out_insets_16b, 0, JOYEER_UI_SAFE_AREA_BYTES);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_default_titlebar_insets(uint8_t* out_insets_12b) {
    if (!out_insets_12b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    write_f32_le(out_insets_12b + 0, JOYEER_UI_WIN32_TITLEBAR_HEIGHT);
    write_f32_le(out_insets_12b + 4, 0.0f);
    write_f32_le(out_insets_12b + 8, JOYEER_UI_WIN32_CAPTION_RIGHT_INSET);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_titlebar_insets(int64_t handle, uint8_t* out_insets_12b) {
    if (!out_insets_12b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    write_f32_le(out_insets_12b + 0, win->titlebar_height);
    write_f32_le(out_insets_12b + 4, win->titlebar_left_inset);
    write_f32_le(out_insets_12b + 8, win->titlebar_right_inset);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_begin_drag(int64_t handle) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    if (win->hwnd && (win->flags & JOYEER_UI_WINDOW_HIDDEN) == 0) {
        if (GetCapture() == win->hwnd) ReleaseCapture();
        SendMessageW(win->hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_toggle_maximize(int64_t handle) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    if (win->hwnd && (win->flags & JOYEER_UI_WINDOW_HIDDEN) == 0 &&
        (win->flags & JOYEER_UI_WINDOW_RESIZABLE) != 0) {
        ShowWindow(win->hwnd, IsZoomed(win->hwnd) ? SW_RESTORE : SW_MAXIMIZE);
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_minimize(int64_t handle) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    if (win->hwnd && (win->flags & JOYEER_UI_WINDOW_HIDDEN) == 0) {
        ShowWindow(win->hwnd, SW_MINIMIZE);
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_is_maximized(int64_t handle) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    return (win->hwnd && IsZoomed(win->hwnd)) ? 1 : 0;
}

static void pump_messages(void) {
    g_win32_resized_this_pump = false;
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (g_win32_resized_this_pump) {
            break;
        }
    }
}

int32_t joyeer_ui_window_wait_events(int64_t handle, int32_t timeout_ms) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;

    pump_messages();
    if (win->event_count > 0) return 1;
    if (timeout_ms == 0) return 0;

    uint64_t deadline_ns = 0;
    if (timeout_ms > 0) {
        deadline_ns = monotonic_ns() + (uint64_t)timeout_ms * 1000000ull;
    }

    while (win->event_count == 0) {
        DWORD wait_ms = INFINITE;
        if (timeout_ms > 0) {
            uint64_t now = monotonic_ns();
            if (now >= deadline_ns) return 0;
            uint64_t rem_ms = (deadline_ns - now + 999999ull) / 1000000ull;
            wait_ms = rem_ms > 0x7FFFFFFFull ? 0x7FFFFFFFu : (DWORD)rem_ms;
        }
        DWORD res = MsgWaitForMultipleObjectsEx(
            0, NULL, wait_ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (res == WAIT_FAILED) {
            return JOYEER_UI_ERR_PLATFORM;
        }
        pump_messages();
        if (win->event_count > 0) return 1;
        if (res == WAIT_TIMEOUT && timeout_ms > 0) {
            if (monotonic_ns() >= deadline_ns) return 0;
        }
    }
    return 1;
}

int32_t joyeer_ui_window_poll_event(int64_t handle, uint8_t* out_event_32b) {
    if (!out_event_32b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    if (win->event_count == 0) return 0;

    memcpy(out_event_32b, win->events[win->event_head].bytes, JOYEER_UI_EVENT_BYTES);
    win->event_head = (win->event_head + 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
    win->event_count--;
    return 1;
}

int32_t joyeer_ui_window_wake_up(int64_t handle) {
    uint32_t slot = 0;
    uint32_t gen = 0;
    if (!decode_handle(handle, &slot, &gen)) return JOYEER_UI_ERR_INVALID_HANDLE;

    int32_t status = JOYEER_UI_ERR_INVALID_HANDLE;
    AcquireSRWLockShared(&g_table_lock);
    if (g_slots[slot].occupied && g_slots[slot].generation == gen && g_slots[slot].hwnd != NULL) {
        if (InterlockedCompareExchange(&g_slots[slot].wake_pending, 1, 0) == 0) {
            if (PostMessageW(g_slots[slot].hwnd, JOYEER_WM_WAKE_UP, 0, 0)) {
                status = JOYEER_UI_OK;
            } else {
                InterlockedExchange(&g_slots[slot].wake_pending, 0);
                status = JOYEER_UI_ERR_PLATFORM;
            }
        } else {
            status = JOYEER_UI_OK;
        }
    }
    ReleaseSRWLockShared(&g_table_lock);
    return status;
}

int32_t joyeer_ui_window_complete_task(int64_t handle, int64_t task_id) {
    if (task_id <= 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    uint32_t slot = 0;
    uint32_t gen = 0;
    if (!decode_handle(handle, &slot, &gen)) return JOYEER_UI_ERR_INVALID_HANDLE;

    int32_t status = JOYEER_UI_ERR_INVALID_HANDLE;
    HWND target_hwnd = NULL;
    bool need_post = false;
    AcquireSRWLockExclusive(&g_table_lock);
    if (g_slots[slot].occupied && g_slots[slot].generation == gen && g_slots[slot].hwnd != NULL) {
        if (g_slots[slot].completed_count < JOYEER_UI_TASK_QUEUE_CAP) {
            uint32_t tail = (g_slots[slot].completed_head + g_slots[slot].completed_count) % JOYEER_UI_TASK_QUEUE_CAP;
            g_slots[slot].completed_tasks[tail] = task_id;
            g_slots[slot].completed_count++;
            status = JOYEER_UI_OK;
            if (InterlockedCompareExchange(&g_slots[slot].wake_pending, 1, 0) == 0) {
                target_hwnd = g_slots[slot].hwnd;
                need_post = true;
            }
        } else {
            status = JOYEER_UI_ERR_PLATFORM;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);

    if (need_post && target_hwnd != NULL) {
        if (!PostMessageW(target_hwnd, JOYEER_WM_WAKE_UP, 0, 0)) {
            InterlockedExchange(&g_slots[slot].wake_pending, 0);
        }
    }
    return status;
}

int64_t joyeer_ui_window_poll_completed_task(int64_t handle) {
    uint32_t slot = 0;
    uint32_t gen = 0;
    if (!decode_handle(handle, &slot, &gen)) return JOYEER_UI_ERR_INVALID_HANDLE;

    int64_t result = JOYEER_UI_ERR_INVALID_HANDLE;
    AcquireSRWLockExclusive(&g_table_lock);
    if (g_slots[slot].occupied && g_slots[slot].generation == gen) {
        if (g_slots[slot].completed_count > 0) {
            result = g_slots[slot].completed_tasks[g_slots[slot].completed_head];
            g_slots[slot].completed_head = (g_slots[slot].completed_head + 1u) % JOYEER_UI_TASK_QUEUE_CAP;
            g_slots[slot].completed_count--;
        } else {
            result = 0;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    return result;
}

uint64_t joyeer_ui_monotonic_ns(void) {
    return monotonic_ns();
}

int32_t joyeer_ui_window_set_ime_rect(
    int64_t handle, float x, float y, float width, float height) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    (void)x; (void)y; (void)width; (void)height;
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_ime_text(
    int64_t handle, uint32_t kind, uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    (void)kind; (void)out_utf8;
    return 0;
}

int32_t joyeer_ui_window_set_cursor(int64_t handle, uint32_t cursor_kind) {
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    win->cursor_kind = cursor_kind;
    SetCursor(LoadCursorW(NULL, win32_cursor_id(cursor_kind)));
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_clipboard_read(uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (!OpenClipboard(NULL)) return 0;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    int32_t result = 0;
    if (data) {
        const wchar_t* wide = (const wchar_t*)GlobalLock(data);
        if (wide) {
            int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
            if (needed > 1) {
                result = needed - 1;
                if (out_utf8 && result <= out_cap) {
                    WideCharToMultiByte(CP_UTF8, 0, wide, -1, (char*)out_utf8, out_cap, NULL, NULL);
                }
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return result;
}

int32_t joyeer_ui_clipboard_write(const uint8_t* text_utf8, int64_t text_len) {
    if (text_len < 0 || (text_len > 0 && !text_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (!OpenClipboard(NULL)) return JOYEER_UI_ERR_PLATFORM;
    EmptyClipboard();
    int wlen = text_len > 0
        ? MultiByteToWideChar(CP_UTF8, 0, (const char*)text_utf8, (int)text_len, NULL, 0)
        : 0;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (size_t)(wlen + 1) * sizeof(wchar_t));
    if (!mem) {
        CloseClipboard();
        return JOYEER_UI_ERR_PLATFORM;
    }
    wchar_t* dst = (wchar_t*)GlobalLock(mem);
    if (wlen > 0) {
        MultiByteToWideChar(CP_UTF8, 0, (const char*)text_utf8, (int)text_len, dst, wlen);
    }
    dst[wlen] = 0;
    GlobalUnlock(mem);
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
        CloseClipboard();
        return JOYEER_UI_ERR_PLATFORM;
    }
    CloseClipboard();
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_open_url(const uint8_t* url_utf8, int64_t url_len) {
    if (url_len <= 0 || !url_utf8) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    const int has_https = (url_len >= 8 && _strnicmp((const char*)url_utf8, "https://", 8) == 0);
    const int has_http = (url_len >= 7 && _strnicmp((const char*)url_utf8, "http://", 7) == 0);
    if (!has_https && !has_http) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char*)url_utf8, (int)url_len, NULL, 0);
    if (wlen <= 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    wchar_t* wide = (wchar_t*)malloc((size_t)(wlen + 1) * sizeof(wchar_t));
    if (!wide) return JOYEER_UI_ERR_PLATFORM;
    MultiByteToWideChar(CP_UTF8, 0, (const char*)url_utf8, (int)url_len, wide, wlen);
    wide[wlen] = 0;
    HINSTANCE res = ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL);
    free(wide);
    return ((INT_PTR)res > 32) ? JOYEER_UI_OK : JOYEER_UI_ERR_PLATFORM;
}

static uint8_t* g_win32_dialog_cache = NULL;
static int32_t g_win32_dialog_cache_len = 0;

static void win32_dialog_clear_cache(void) {
    AcquireSRWLockExclusive(&g_table_lock);
    free(g_win32_dialog_cache);
    g_win32_dialog_cache = NULL;
    g_win32_dialog_cache_len = 0;
    ReleaseSRWLockExclusive(&g_table_lock);
}

static wchar_t* win32_utf8_to_wide(const uint8_t* utf8, int64_t len) {
    if (!utf8 || len <= 0) return NULL;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, (const char*)utf8, (int)len, NULL, 0);
    if (wlen <= 0) return NULL;
    wchar_t* out = (wchar_t*)malloc((size_t)(wlen + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, (const char*)utf8, (int)len, out, wlen);
    out[wlen] = 0;
    return out;
}

static HWND win32_active_owner_hwnd(void) {
    HWND active = GetActiveWindow();
    if (active && IsWindow(active)) return active;
    AcquireSRWLockShared(&g_table_lock);
    HWND found = NULL;
    for (uint32_t i = 0; i < JOYEER_UI_MAX_WINDOWS; ++i) {
        if (g_slots[i].occupied && g_slots[i].hwnd && IsWindowVisible(g_slots[i].hwnd)) {
            found = g_slots[i].hwnd;
            break;
        }
    }
    ReleaseSRWLockShared(&g_table_lock);
    return found;
}

static bool win32_append_wide_as_utf8(
    uint8_t** buf, size_t* len, size_t* cap, const wchar_t* wide, bool add_nul_sep) {
    if (!wide || !wide[0]) return true;
    int ulen = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (ulen <= 1) return true;
    size_t add = (size_t)(ulen - 1);
    size_t extra = add_nul_sep ? 1u : 0u;
    if (*len + extra + add + 1u > *cap) {
        size_t next_cap = (*cap == 0) ? 512u : (*cap * 2u);
        while (next_cap < *len + extra + add + 1u) next_cap *= 2u;
        uint8_t* grown = (uint8_t*)realloc(*buf, next_cap);
        if (!grown) return false;
        *buf = grown;
        *cap = next_cap;
    }
    if (add_nul_sep) {
        (*buf)[(*len)++] = 0;
    }
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, (char*)(*buf + *len), (int)add + 1, NULL, NULL);
    *len += add;
    return true;
}

static void win32_apply_dialog_filters(IFileDialog* dlg, const uint8_t* filters_utf8, int64_t filters_len) {
    if (!dlg || !filters_utf8 || filters_len <= 0) return;
    // Parse "<name>\t<ext1>,<ext2>\n..." into COMDLG_FILTERSPEC array (up to 16 entries).
    COMDLG_FILTERSPEC specs[16];
    wchar_t* names[16];
    wchar_t* patterns[16];
    UINT count = 0;

    int64_t pos = 0;
    while (pos < filters_len && count < 16) {
        int64_t line_start = pos;
        while (pos < filters_len && filters_utf8[pos] != '\n') pos++;
        int64_t line_end = pos;
        if (pos < filters_len && filters_utf8[pos] == '\n') pos++;
        if (line_end <= line_start) continue;

        int64_t tab = -1;
        for (int64_t k = line_start; k < line_end; ++k) {
            if (filters_utf8[k] == '\t') { tab = k; break; }
        }
        const uint8_t* name_ptr = filters_utf8 + line_start;
        int64_t name_len = (tab >= 0) ? (tab - line_start) : (line_end - line_start);
        const uint8_t* exts_ptr = (tab >= 0) ? (filters_utf8 + tab + 1) : NULL;
        int64_t exts_len = (tab >= 0) ? (line_end - tab - 1) : 0;
        if (name_len <= 0 || exts_len <= 0) continue;

        // Build "*.ext1;*.ext2" UTF-8 pattern string.
        size_t pat_cap = (size_t)exts_len * 3u + 8u;
        char* pat_utf8 = (char*)malloc(pat_cap);
        if (!pat_utf8) continue;
        size_t pat_len = 0;
        int64_t ep = 0;
        while (ep < exts_len) {
            int64_t es = ep;
            while (ep < exts_len && exts_ptr[ep] != ',') ep++;
            int64_t ee = ep;
            if (ep < exts_len && exts_ptr[ep] == ',') ep++;
            while (es < ee && (exts_ptr[es] == ' ' || exts_ptr[es] == '.')) es++;
            while (ee > es && exts_ptr[ee - 1] == ' ') ee--;
            if (ee <= es) continue;
            if (pat_len > 0) pat_utf8[pat_len++] = ';';
            if (ee - es == 1 && exts_ptr[es] == '*') {
                pat_utf8[pat_len++] = '*';
                pat_utf8[pat_len++] = '.';
                pat_utf8[pat_len++] = '*';
            } else {
                pat_utf8[pat_len++] = '*';
                pat_utf8[pat_len++] = '.';
                memcpy(pat_utf8 + pat_len, exts_ptr + es, (size_t)(ee - es));
                pat_len += (size_t)(ee - es);
            }
        }
        if (pat_len == 0) {
            free(pat_utf8);
            continue;
        }
        wchar_t* wname = win32_utf8_to_wide(name_ptr, name_len);
        wchar_t* wpat = win32_utf8_to_wide((const uint8_t*)pat_utf8, (int64_t)pat_len);
        free(pat_utf8);
        if (!wname || !wpat) {
            free(wname);
            free(wpat);
            continue;
        }
        names[count] = wname;
        patterns[count] = wpat;
        specs[count].pszName = wname;
        specs[count].pszSpec = wpat;
        count++;
    }

    if (count > 0) {
        dlg->lpVtbl->SetFileTypes(dlg, count, specs);
        dlg->lpVtbl->SetFileTypeIndex(dlg, 1);
    }
    for (UINT i = 0; i < count; ++i) {
        free(names[i]);
        free(patterns[i]);
    }
}

int32_t joyeer_ui_dialog_file(
    uint32_t kind,
    const uint8_t* title_utf8, int64_t title_len,
    const uint8_t* default_path_utf8, int64_t default_path_len,
    const uint8_t* default_name_utf8, int64_t default_name_len,
    const uint8_t* filters_utf8, int64_t filters_len,
    uint8_t* out_utf8, int32_t out_cap) {
    if (kind > JOYEER_UI_DIALOG_SAVE_FILE) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (title_len < 0 || (title_len > 0 && !title_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (default_path_len < 0 || (default_path_len > 0 && !default_path_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (default_name_len < 0 || (default_name_len > 0 && !default_name_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (filters_len < 0 || (filters_len > 0 && !filters_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (out_cap < 0 || (out_cap > 0 && !out_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;

    win32_dialog_clear_cache();

    HRESULT co_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool should_uninit = SUCCEEDED(co_hr);
    if (FAILED(co_hr) && co_hr != RPC_E_CHANGED_MODE) {
        return JOYEER_UI_ERR_PLATFORM;
    }

    IFileDialog* dlg = NULL;
    IFileOpenDialog* open_dlg = NULL;
    HRESULT hr = E_FAIL;
    if (kind == JOYEER_UI_DIALOG_SAVE_FILE) {
        IFileSaveDialog* save_dlg = NULL;
        hr = CoCreateInstance(
            &JOYEER_CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER,
            &JOYEER_IID_IFileSaveDialog, (void**)&save_dlg);
        if (SUCCEEDED(hr) && save_dlg) {
            dlg = (IFileDialog*)save_dlg;
        }
    } else {
        hr = CoCreateInstance(
            &JOYEER_CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
            &JOYEER_IID_IFileOpenDialog, (void**)&open_dlg);
        if (SUCCEEDED(hr) && open_dlg) {
            dlg = (IFileDialog*)open_dlg;
        }
    }

    if (FAILED(hr) || !dlg) {
        if (should_uninit) CoUninitialize();
        return JOYEER_UI_ERR_PLATFORM;
    }

    DWORD opts = 0;
    if (SUCCEEDED(dlg->lpVtbl->GetOptions(dlg, &opts))) {
        opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
        if (kind == JOYEER_UI_DIALOG_OPEN_FOLDER) {
            opts |= FOS_PICKFOLDERS;
        } else if (kind == JOYEER_UI_DIALOG_OPEN_FILES) {
            opts |= FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST;
        } else if (kind == JOYEER_UI_DIALOG_OPEN_FILE) {
            opts |= FOS_FILEMUSTEXIST;
        } else if (kind == JOYEER_UI_DIALOG_SAVE_FILE) {
            opts |= FOS_OVERWRITEPROMPT;
        }
        dlg->lpVtbl->SetOptions(dlg, opts);
    }

    wchar_t* wtitle = win32_utf8_to_wide(title_utf8, title_len);
    if (wtitle) {
        dlg->lpVtbl->SetTitle(dlg, wtitle);
        free(wtitle);
    }

    wchar_t* wname = win32_utf8_to_wide(default_name_utf8, default_name_len);
    if (wname) {
        dlg->lpVtbl->SetFileName(dlg, wname);
        free(wname);
    }

    wchar_t* wpath = win32_utf8_to_wide(default_path_utf8, default_path_len);
    if (wpath) {
        IShellItem* folder_item = NULL;
        if (SUCCEEDED(SHCreateItemFromParsingName(wpath, NULL, &JOYEER_IID_IShellItem, (void**)&folder_item)) && folder_item) {
            dlg->lpVtbl->SetFolder(dlg, folder_item);
            folder_item->lpVtbl->Release(folder_item);
        }
        free(wpath);
    }

    if (kind != JOYEER_UI_DIALOG_OPEN_FOLDER) {
        win32_apply_dialog_filters(dlg, filters_utf8, filters_len);
    }

    HWND owner = win32_active_owner_hwnd();
    hr = dlg->lpVtbl->Show(dlg, owner);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        dlg->lpVtbl->Release(dlg);
        if (should_uninit) CoUninitialize();
        return 0;
    }
    if (FAILED(hr)) {
        dlg->lpVtbl->Release(dlg);
        if (should_uninit) CoUninitialize();
        return JOYEER_UI_ERR_PLATFORM;
    }

    uint8_t* packed = NULL;
    size_t packed_len = 0;
    size_t packed_cap = 0;
    bool ok = true;

    if (kind == JOYEER_UI_DIALOG_OPEN_FILES && open_dlg) {
        IShellItemArray* items = NULL;
        if (SUCCEEDED(open_dlg->lpVtbl->GetResults(open_dlg, &items)) && items) {
            DWORD count = 0;
            items->lpVtbl->GetCount(items, &count);
            for (DWORD i = 0; i < count && ok; ++i) {
                IShellItem* item = NULL;
                if (SUCCEEDED(items->lpVtbl->GetItemAt(items, i, &item)) && item) {
                    PWSTR path = NULL;
                    if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &path)) && path) {
                        ok = win32_append_wide_as_utf8(&packed, &packed_len, &packed_cap, path, packed_len > 0);
                        CoTaskMemFree(path);
                    }
                    item->lpVtbl->Release(item);
                }
            }
            items->lpVtbl->Release(items);
        }
    } else {
        IShellItem* item = NULL;
        if (SUCCEEDED(dlg->lpVtbl->GetResult(dlg, &item)) && item) {
            PWSTR path = NULL;
            if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &path)) && path) {
                ok = win32_append_wide_as_utf8(&packed, &packed_len, &packed_cap, path, false);
                CoTaskMemFree(path);
            }
            item->lpVtbl->Release(item);
        }
    }

    dlg->lpVtbl->Release(dlg);
    if (should_uninit) CoUninitialize();

    if (!ok) {
        free(packed);
        return JOYEER_UI_ERR_PLATFORM;
    }
    if (packed_len == 0) {
        free(packed);
        return 0;
    }
    if (packed_len > (size_t)INT32_MAX) {
        free(packed);
        return JOYEER_UI_ERR_PLATFORM;
    }

    int32_t total_len = (int32_t)packed_len;
    if (out_utf8 && total_len <= out_cap) {
        memcpy(out_utf8, packed, packed_len);
        free(packed);
        return total_len;
    }

    AcquireSRWLockExclusive(&g_table_lock);
    free(g_win32_dialog_cache);
    g_win32_dialog_cache = packed;
    g_win32_dialog_cache_len = total_len;
    ReleaseSRWLockExclusive(&g_table_lock);
    return total_len;
}

int32_t joyeer_ui_dialog_read_result(uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0 || (out_cap > 0 && !out_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    AcquireSRWLockExclusive(&g_table_lock);
    int32_t len = g_win32_dialog_cache_len;
    if (len > 0 && g_win32_dialog_cache && out_utf8 && len <= out_cap) {
        memcpy(out_utf8, g_win32_dialog_cache, (size_t)len);
        free(g_win32_dialog_cache);
        g_win32_dialog_cache = NULL;
        g_win32_dialog_cache_len = 0;
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    return len;
}

int32_t joyeer_ui_dialog_alert(
    uint32_t level,
    uint32_t buttons,
    const uint8_t* title_utf8, int64_t title_len,
    const uint8_t* message_utf8, int64_t message_len) {
    if (level > JOYEER_UI_ALERT_ERROR || buttons > JOYEER_UI_ALERT_BUTTONS_YES_NO) {
        return JOYEER_UI_ERR_INVALID_ARGUMENT;
    }
    if (title_len < 0 || (title_len > 0 && !title_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    if (message_len < 0 || (message_len > 0 && !message_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;

    wchar_t* wtitle = win32_utf8_to_wide(title_utf8, title_len);
    wchar_t* wmsg = win32_utf8_to_wide(message_utf8, message_len);

    UINT mb_flags = MB_APPLMODAL;
    if (level == JOYEER_UI_ALERT_WARNING) mb_flags |= MB_ICONWARNING;
    else if (level == JOYEER_UI_ALERT_ERROR) mb_flags |= MB_ICONERROR;
    else mb_flags |= MB_ICONINFORMATION;

    if (buttons == JOYEER_UI_ALERT_BUTTONS_OK_CANCEL) mb_flags |= MB_OKCANCEL;
    else if (buttons == JOYEER_UI_ALERT_BUTTONS_YES_NO) mb_flags |= MB_YESNO;
    else mb_flags |= MB_OK;

    HWND owner = win32_active_owner_hwnd();
    int res = MessageBoxW(owner, wmsg ? wmsg : L"", wtitle ? wtitle : L"", mb_flags);
    free(wtitle);
    free(wmsg);

    if (res == IDYES) return JOYEER_UI_ALERT_RESPONSE_YES;
    if (res == IDNO) return JOYEER_UI_ALERT_RESPONSE_NO;
    if (res == IDCANCEL) return JOYEER_UI_ALERT_RESPONSE_CANCEL;
    if (res == IDOK) return JOYEER_UI_ALERT_RESPONSE_OK;
    return JOYEER_UI_ERR_PLATFORM;
}

int32_t joyeer_ui_atlas_create(
    int64_t window, uint32_t atlas_id,
    uint32_t width, uint32_t height, uint32_t format) {
    if (!joyeer_ui_internal_lookup_window(window)) return JOYEER_UI_ERR_INVALID_HANDLE;
    return joyeer_ui_internal_atlas_create(atlas_id, width, height, format);
}

int32_t joyeer_ui_atlas_upload(
    int64_t window, uint32_t atlas_id,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    const uint8_t* pixels, int64_t pixels_len) {
    if (!joyeer_ui_internal_lookup_window(window)) return JOYEER_UI_ERR_INVALID_HANDLE;
    return joyeer_ui_internal_atlas_upload(atlas_id, x, y, width, height, pixels, pixels_len);
}

int32_t joyeer_ui_frame_submit_batched(
    int64_t handle,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count,
    const uint8_t* batches, int64_t batch_count) {
    if (quad_count < 0 || shadow_count < 0 || mono_count < 0 || poly_count < 0 || batch_count < 0) {
        return JOYEER_UI_ERR_INVALID_ARGUMENT;
    }
    if ((quad_count > 0 && !quads) ||
        (shadow_count > 0 && !shadows) ||
        (mono_count > 0 && !mono_sprites) ||
        (poly_count > 0 && !poly_sprites) ||
        (batch_count > 0 && !batches)) {
        return JOYEER_UI_ERR_INVALID_ARGUMENT;
    }
    JoyeerUiWindow* win = joyeer_ui_internal_lookup_window(handle);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;

    return joyeer_ui_internal_renderer_submit(
        win,
        clear_r, clear_g, clear_b, clear_a,
        quads, quad_count,
        shadows, shadow_count,
        mono_sprites, mono_count,
        poly_sprites, poly_count,
        batches, batch_count);
}

int32_t joyeer_ui_frame_submit(
    int64_t handle,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count) {
    return joyeer_ui_frame_submit_batched(
        handle,
        clear_r, clear_g, clear_b, clear_a,
        quads, quad_count,
        shadows, shadow_count,
        mono_sprites, mono_count,
        poly_sprites, poly_count,
        NULL, 0);
}

#endif /* _WIN32 */
