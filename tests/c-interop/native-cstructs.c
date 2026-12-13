#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Small4 {
    int16_t a;
    uint8_t b;
    bool c;
} Small4;

typedef struct MixedBool {
    bool first;
    int32_t value;
    bool last;
} MixedBool;

typedef struct Point2D {
    double x;
    double y;
} Point2D;

typedef struct Size2D {
    double width;
    double height;
} Size2D;

typedef struct Rect4D {
    Point2D origin;
    Size2D size;
} Rect4D;

typedef struct FiveDoubles {
    double a;
    double b;
    double c;
    double d;
    double e;
} FiveDoubles;

typedef struct Time24 {
    int64_t value;
    int32_t timescale;
    uint32_t flags;
    int64_t epoch;
} Time24;

typedef struct InnerPad {
    int32_t a;
    uint8_t b;
} InnerPad;

typedef struct OuterPad {
    InnerPad inner;
    uint8_t tail;
} OuterPad;

Small4 cinterop_small4_roundtrip(Small4 s) {
    Small4 out;
    out.a = (int16_t)(s.a + 10);
    out.b = (uint8_t)(s.b ^ 0xFFu);
    out.c = !s.c;
    return out;
}

MixedBool cinterop_mixed_bool_roundtrip(MixedBool m) {
    MixedBool out;
    out.first = !m.first;
    out.value = m.value * 2 + (m.first ? 1 : 0) + (m.last ? 10 : 0);
    out.last = m.first && !m.last;
    return out;
}

Point2D cinterop_point_add(Point2D a, Point2D b) {
    Point2D out = {a.x + b.x, a.y + b.y};
    return out;
}

Rect4D cinterop_rect_inset(Rect4D r, double dx, double dy) {
    Rect4D out;
    out.origin.x = r.origin.x + dx;
    out.origin.y = r.origin.y + dy;
    out.size.width = r.size.width - dx * 2.0;
    out.size.height = r.size.height - dy * 2.0;
    return out;
}

FiveDoubles cinterop_five_doubles_scale(FiveDoubles v, double factor) {
    FiveDoubles out = {v.a * factor, v.b * factor, v.c * factor, v.d * factor, v.e * factor};
    return out;
}

Time24 cinterop_time24_advance(Time24 t, int64_t delta) {
    Time24 out = {t.value + delta, t.timescale, t.flags | 1u, t.epoch + 1};
    return out;
}

OuterPad cinterop_outer_pad_check(OuterPad o) {
    OuterPad out;
    out.inner.a = o.inner.a + (int32_t)sizeof(OuterPad);
    out.inner.b = (uint8_t)(o.inner.b + (uint8_t)offsetof(OuterPad, tail));
    out.tail = (uint8_t)(o.tail + 1u);
    return out;
}

typedef Rect4D (*RectCallbackFn)(Rect4D r, Time24 t);

Rect4D cinterop_invoke_rect_callback(int64_t fn_addr, Rect4D r, Time24 t) {
    RectCallbackFn fn = (RectCallbackFn)(uintptr_t)fn_addr;
    return fn(r, t);
}

static int32_t zero_arg_provider(void) {
    return 9876;
}

static int32_t write_buf_provider(uint8_t* dst, int32_t count, Point2D pt) {
    if (count < 2) return -1;
    dst[0] = (uint8_t)(int)pt.x;
    dst[1] = (uint8_t)(int)pt.y;
    return 2;
}

int64_t cinterop_fn_addr_zero(void) {
    return (int64_t)(uintptr_t)&zero_arg_provider;
}

int64_t cinterop_fn_addr_rect_inset(void) {
    return (int64_t)(uintptr_t)&cinterop_rect_inset;
}

int64_t cinterop_fn_addr_time24(void) {
    return (int64_t)(uintptr_t)&cinterop_time24_advance;
}

int64_t cinterop_fn_addr_write_buf(void) {
    return (int64_t)(uintptr_t)&write_buf_provider;
}

typedef struct Odd3 {
    uint8_t a;
    uint8_t b;
    uint8_t c;
} Odd3;

typedef struct Float4 {
    float a;
    float b;
    float c;
    float d;
} Float4;

typedef struct FloatDouble {
    float f;
    double d;
} FloatDouble;

typedef struct Pair16 {
    int64_t x;
    int64_t y;
} Pair16;

typedef struct Pad24 {
    bool a;
    int64_t b;
    uint8_t c;
} Pad24;

Odd3 cinterop_odd3_roundtrip(Odd3 v) {
    Odd3 out = {(uint8_t)(v.a + 1u), (uint8_t)(v.b + 2u), (uint8_t)(v.c + 3u)};
    return out;
}

Float4 cinterop_float4_add(Float4 a, Float4 b) {
    Float4 out = {a.a + b.a, a.b + b.b, a.c + b.c, a.d + b.d};
    return out;
}

FloatDouble cinterop_float_double_roundtrip(FloatDouble v) {
    FloatDouble out = {v.f + 1.5f, v.d + 2.5};
    return out;
}

// 8 prior GP args force Small4 onto the stack on ARM64 (Darwin must reserve an 8-byte slot).
uint32_t cinterop_darwin_stack_small4(
        int64_t a, int64_t b, int64_t c, int64_t d,
        int64_t e, int64_t f, int64_t g, int64_t h,
        Small4 x, uint32_t tail) {
    return (uint32_t)(a + b + c + d + e + f + g + h) + (uint32_t)x.a + (uint32_t)x.b + (x.c ? 1u : 0u) + tail;
}

// 5 prior GP args force Pair16 to straddle the SysV x86-64 6-GP-register limit (must spill via byval).
int64_t cinterop_sysv_straddle_pair16(
        int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, Pair16 p) {
    return a + b + c + d + e + p.x + p.y;
}

typedef Pad24 (*Pad24CallbackFn)(int64_t seed);

// Pre-fills sret storage with 0xAA and checks that Joyeer's callback zeroes interior/tail padding at -O0 and -O2.
int32_t cinterop_verify_pad24_callback_padding(int64_t fn_addr, int64_t seed) {
    Pad24CallbackFn fn = (Pad24CallbackFn)(uintptr_t)fn_addr;
    // Poison stack slot before invoking sret callback.
    unsigned char raw[sizeof(Pad24)];
    for (size_t i = 0; i < sizeof(raw); ++i) raw[i] = 0xAAu;
    Pad24* slot = (Pad24*)(void*)raw;
    *slot = fn(seed);
    if (!slot->a || slot->b != seed + 100 || slot->c != 77u) return -1;
    // Check interior padding [1..7] and tail padding [17..23] are all zeroed.
    for (size_t i = 1; i < offsetof(Pad24, b); ++i) {
        if (raw[i] != 0u) return -(int32_t)(100 + i);
    }
    for (size_t i = offsetof(Pad24, c) + 1; i < sizeof(Pad24); ++i) {
        if (raw[i] != 0u) return -(int32_t)(200 + i);
    }
    return 1;
}

static void void_provider(uint8_t* dst, int32_t val) {
    dst[0] = (uint8_t)val;
}

int64_t cinterop_fn_addr_void(void) {
    return (int64_t)(uintptr_t)&void_provider;
}

