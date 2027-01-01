#if defined(__APPLE__) && !TARGET_OS_IPHONE

@import Cocoa;
@import QuartzCore;
@import UniformTypeIdentifiers;

#include "ui_native.h"

#include <math.h>
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define JOYEER_UI_MAX_WINDOWS 64u

typedef struct MacWindowSlot {
    uint32_t generation;
    bool occupied;
    JoyeerUiAppleWindow* window;
} MacWindowSlot;

static os_unfair_lock g_mac_lock = OS_UNFAIR_LOCK_INIT;
static MacWindowSlot g_mac_slots[JOYEER_UI_MAX_WINDOWS];

static void mac_write_u32_le(uint8_t* dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void mac_write_u64_le(uint8_t* dst, uint64_t v) {
    for (int i = 0; i < 8; ++i) dst[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
}

static void mac_write_f32_le(uint8_t* dst, float v) {
    uint32_t bits = 0;
    memcpy(&bits, &v, sizeof(bits));
    mac_write_u32_le(dst, bits);
}

static int64_t mac_encode_handle(uint32_t slot, uint32_t generation) {
    return ((int64_t)generation << 16) | (int64_t)(slot + 1u);
}

static bool mac_decode_handle(int64_t handle, uint32_t* out_slot, uint32_t* out_gen) {
    if (handle <= 0) return false;
    uint32_t slot_plus_one = (uint32_t)(handle & 0xFFFF);
    uint32_t gen = (uint32_t)(((uint64_t)handle >> 16) & 0xFFFFFFFFu);
    if (slot_plus_one == 0 || slot_plus_one > JOYEER_UI_MAX_WINDOWS || gen == 0) return false;
    *out_slot = slot_plus_one - 1u;
    *out_gen = gen;
    return true;
}

static JoyeerUiAppleWindow* mac_lookup_locked(int64_t handle) {
    uint32_t slot = 0, gen = 0;
    if (!mac_decode_handle(handle, &slot, &gen)) return NULL;
    if (!g_mac_slots[slot].occupied || g_mac_slots[slot].generation != gen) return NULL;
    return g_mac_slots[slot].window;
}

uint64_t joyeer_ui_monotonic_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

float joyeer_ui_bits_to_f32(uint32_t bits) {
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static uint32_t mac_modifiers(NSEventModifierFlags flags) {
    uint32_t m = 0;
    if (flags & NSEventModifierFlagShift) m |= JOYEER_UI_MOD_SHIFT;
    if (flags & NSEventModifierFlagControl) m |= JOYEER_UI_MOD_CTRL;
    if (flags & NSEventModifierFlagOption) m |= JOYEER_UI_MOD_ALT;
    if (flags & NSEventModifierFlagCommand) m |= JOYEER_UI_MOD_META;
    return m;
}

static void mac_push_event_locked(
    JoyeerUiAppleWindow* win,
    uint32_t kind, uint32_t modifiers,
    float x, float y, uint32_t a, uint32_t b) {
    if (!win) return;
    JoyeerUiEventRecord rec;
    rec.kind = kind;
    mac_write_u32_le(rec.bytes + 0, kind);
    mac_write_u32_le(rec.bytes + 4, modifiers);
    mac_write_f32_le(rec.bytes + 8, x);
    mac_write_f32_le(rec.bytes + 12, y);
    mac_write_u32_le(rec.bytes + 16, a);
    mac_write_u32_le(rec.bytes + 20, b);
    mac_write_u64_le(rec.bytes + 24, joyeer_ui_monotonic_ns());

    if (win->event_count > 0 &&
        (kind == JOYEER_UI_EVENT_MOUSE_MOVE || kind == JOYEER_UI_EVENT_RESIZED)) {
        uint32_t tail = (win->event_head + win->event_count - 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
        if (win->events[tail].kind == kind) {
            win->events[tail] = rec;
            return;
        }
    }
    if (win->event_count == JOYEER_UI_EVENT_QUEUE_CAP) {
        if (win->events[win->event_head].kind == JOYEER_UI_EVENT_CLOSE_REQUESTED) {
            return;
        }
        win->event_head = (win->event_head + 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
        win->event_count -= 1u;
    }
    uint32_t idx = (win->event_head + win->event_count) % JOYEER_UI_EVENT_QUEUE_CAP;
    win->events[idx] = rec;
    win->event_count += 1u;
}

static void mac_refresh_titlebar_insets(JoyeerUiAppleWindow* win, NSWindow* nswin) {
    if (!win || (win->flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) == 0) return;
    float h = 40.0f;
    float left = 78.0f;
    if (nswin) {
        if ((nswin.styleMask & NSWindowStyleMaskFullScreen) != 0) {
            left = 0.0f;
        } else {
            NSView* contentView = nswin.contentView;
            if (contentView) {
                NSRect cb = contentView.bounds;
                NSRect lr = nswin.contentLayoutRect;
                CGFloat rawH = cb.size.height - lr.size.height;
                if (rawH >= 32.0 && rawH <= 64.0) {
                    h = (float)round(rawH);
                }
                NSButton* zoomBtn = [nswin standardWindowButton:NSWindowZoomButton];
                if (zoomBtn && zoomBtn.superview) {
                    NSRect zr = [contentView convertRect:zoomBtn.bounds fromView:zoomBtn];
                    float rightEdge = (float)NSMaxX(zr);
                    if (rightEdge >= 40.0f && rightEdge <= 120.0f) {
                        left = ceilf(rightEdge + 12.0f);
                    }
                    float midY = (float)NSMidY(zr);
                    if (midY >= 14.0f && midY <= 30.0f) {
                        h = (float)round(midY * 2.0f);
                    }
                }
            }
        }
    }
    os_unfair_lock_lock(&g_mac_lock);
    win->titlebar_height = h;
    win->titlebar_left_inset = left;
    win->titlebar_right_inset = 0.0f;
    os_unfair_lock_unlock(&g_mac_lock);
}

static bool mac_is_on_traffic_lights(NSWindow* nswin, NSPoint locInWindow) {
    if (!nswin) return false;
    NSWindowButton buttons[3] = {
        NSWindowCloseButton,
        NSWindowMiniaturizeButton,
        NSWindowZoomButton,
    };
    for (int i = 0; i < 3; ++i) {
        NSButton* btn = [nswin standardWindowButton:buttons[i]];
        if (btn && !btn.hidden && btn.superview) {
            NSRect r = NSInsetRect([btn convertRect:btn.bounds toView:nil], -2.0, -2.0);
            if (NSPointInRect(locInWindow, r)) return true;
        }
    }
    return false;
}

@interface JoyeerMacWindowDelegate : NSObject <NSWindowDelegate> {
@public
    JoyeerUiAppleWindow* win;
}
@end

@implementation JoyeerMacWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)sender {
    (void)sender;
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_CLOSE_REQUESTED, 0, 0.0f, 0.0f, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
    return NO;
}
- (void)windowDidResize:(NSNotification*)notification {
    NSWindow* nswin = (NSWindow*)notification.object;
    NSRect content = nswin.contentView.bounds;
    CGFloat scale = nswin.backingScaleFactor > 0.0 ? nswin.backingScaleFactor : 1.0;
    uint32_t lw = content.size.width > 0.0 ? (uint32_t)llround(content.size.width) : 0u;
    uint32_t lh = content.size.height > 0.0 ? (uint32_t)llround(content.size.height) : 0u;
    uint32_t pw = (uint32_t)llround(content.size.width * scale);
    uint32_t ph = (uint32_t)llround(content.size.height * scale);
    mac_refresh_titlebar_insets(win, nswin);
    os_unfair_lock_lock(&g_mac_lock);
    if (win) {
        win->logical_width = lw;
        win->logical_height = lh;
        win->physical_width = pw;
        win->physical_height = ph;
        win->dpi_scale = (float)scale;
        mac_push_event_locked(win, JOYEER_UI_EVENT_RESIZED, 0, 0.0f, 0.0f, pw, ph);
    }
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)windowDidEnterFullScreen:(NSNotification*)notification {
    NSWindow* nswin = (NSWindow*)notification.object;
    mac_refresh_titlebar_insets(win, nswin);
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_SAFE_AREA, 0, 0.0f, 0.0f, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)windowDidExitFullScreen:(NSNotification*)notification {
    NSWindow* nswin = (NSWindow*)notification.object;
    mac_refresh_titlebar_insets(win, nswin);
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_SAFE_AREA, 0, 0.0f, 0.0f, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)windowDidChangeBackingProperties:(NSNotification*)notification {
    NSWindow* nswin = (NSWindow*)notification.object;
    NSRect content = nswin.contentView.bounds;
    CGFloat scale = nswin.backingScaleFactor > 0.0 ? nswin.backingScaleFactor : 1.0;
    uint32_t pw = (uint32_t)llround(content.size.width * scale);
    uint32_t ph = (uint32_t)llround(content.size.height * scale);
    os_unfair_lock_lock(&g_mac_lock);
    if (win) {
        win->physical_width = pw;
        win->physical_height = ph;
        win->dpi_scale = (float)scale;
        mac_push_event_locked(win, JOYEER_UI_EVENT_DPI_CHANGED, 0, (float)scale, 0.0f, pw, ph);
    }
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)windowDidBecomeKey:(NSNotification*)notification {
    NSWindow* nswin = (NSWindow*)notification.object;
    NSView* view = nil;
    BOOL imeActive = NO;
    os_unfair_lock_lock(&g_mac_lock);
    if (win) {
        view = (NSView*)win->native_view;
        imeActive = (win->ime_h > 0.0f);
    }
    mac_push_event_locked(win, JOYEER_UI_EVENT_FOCUS_CHANGED, 0, 0.0f, 0.0f, 0, 1);
    os_unfair_lock_unlock(&g_mac_lock);
    if (nswin && view) {
        if (nswin.firstResponder != view) {
            [nswin makeFirstResponder:view];
        }
        if (imeActive) {
            [[view inputContext] activate];
            [[view inputContext] invalidateCharacterCoordinates];
            NSAccessibilityPostNotification(view, NSAccessibilityFocusedUIElementChangedNotification);
        }
    }
}
- (void)windowDidResignKey:(NSNotification*)notification {
    (void)notification;
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_FOCUS_CHANGED, 0, 0.0f, 0.0f, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
@end

static uint32_t mac_normalize_keycode(NSEvent* event) {
    unsigned short kc = event.keyCode;
    switch (kc) {
        case 51: return 8u;   // Backspace
        case 48: return 9u;   // Tab
        case 36: return 13u;  // Return
        case 76: return 13u;  // Numpad Enter
        case 53: return 27u;  // Escape
        case 49: return 32u;  // Space
        case 116: return 33u; // Page Up
        case 121: return 34u; // Page Down
        case 119: return 35u; // End
        case 115: return 36u; // Home
        case 123: return 37u; // Left
        case 126: return 38u; // Up
        case 124: return 39u; // Right
        case 125: return 40u; // Down
        case 117: return 46u; // Forward Delete
        default: break;
    }
    NSString* chars = event.charactersIgnoringModifiers;
    if (chars.length > 0) {
        unichar ch = [chars characterAtIndex:0];
        if (ch >= 'a' && ch <= 'z') return (uint32_t)(ch - 'a' + 'A');
        if (ch >= 'A' && ch <= 'Z') return (uint32_t)ch;
        if (ch >= '0' && ch <= '9') return (uint32_t)ch;
    }
    return (uint32_t)kc;
}

@interface JoyeerMacView : NSView <NSTextInputClient> {
@public
    JoyeerUiAppleWindow* win;
    BOOL ime_handled_keydown;
    BOOL ime_did_command;
    NSString* marked_text;
    NSRange marked_selected_range;
}
- (void)clearMarkedTextLocal;
@end

@implementation JoyeerMacView
- (void)dealloc {
    [self->marked_text release];
    self->marked_text = nil;
    [super dealloc];
}
- (void)clearMarkedTextLocal {
    [self->marked_text release];
    self->marked_text = nil;
    self->marked_selected_range = NSMakeRange(0, 0);
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }

- (NSPoint)logicalPoint:(NSEvent*)event {
    return [self convertPoint:event.locationInWindow fromView:nil];
}
- (void)mouseMoved:(NSEvent*)event {
    NSPoint p = [self logicalPoint:event];
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_MOUSE_MOVE, mac_modifiers(event.modifierFlags),
        (float)p.x, (float)p.y, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)mouseDragged:(NSEvent*)event { [self mouseMoved:event]; }
- (void)mouseDown:(NSEvent*)event {
    if (self.window && self.window.firstResponder != self) {
        [self.window makeFirstResponder:self];
    }
    if ([self hasMarkedText]) {
        [[self inputContext] handleEvent:event];
    }
    NSPoint p = [self logicalPoint:event];
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_MOUSE_DOWN, mac_modifiers(event.modifierFlags),
        (float)p.x, (float)p.y, JOYEER_UI_MOUSE_LEFT, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)mouseUp:(NSEvent*)event {
    NSPoint p = [self logicalPoint:event];
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_MOUSE_UP, mac_modifiers(event.modifierFlags),
        (float)p.x, (float)p.y, JOYEER_UI_MOUSE_LEFT, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)scrollWheel:(NSEvent*)event {
    NSPoint p = [self logicalPoint:event];
    NSRect b = [self bounds];
    float dx = (float)(event.hasPreciseScrollingDeltas ? event.scrollingDeltaX : event.scrollingDeltaX * 16.0);
    float dy = (float)(event.hasPreciseScrollingDeltas ? event.scrollingDeltaY : event.scrollingDeltaY * 16.0);
    uint32_t mods = mac_modifiers(event.modifierFlags);
    os_unfair_lock_lock(&g_mac_lock);
    if (p.x >= 0.0 && p.x < b.size.width && p.y >= 0.0 && p.y < b.size.height) {
        mac_push_event_locked(win, JOYEER_UI_EVENT_MOUSE_MOVE, mods, (float)p.x, (float)p.y, 0, 0);
    }
    mac_push_event_locked(win, JOYEER_UI_EVENT_MOUSE_WHEEL, mods,
        dx, dy, 0, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}
- (void)flagsChanged:(NSEvent*)event {
    [[self inputContext] handleEvent:event];
}
- (void)keyDown:(NSEvent*)event {
    uint32_t mods = mac_modifiers(event.modifierFlags);
    uint32_t kc = mac_normalize_keycode(event);
    BOOL hadMarked = [self hasMarkedText];
    BOOL imeActive = NO;
    os_unfair_lock_lock(&g_mac_lock);
    imeActive = (win && win->ime_h > 0.0f);
    if (win && win->ime_preedit_len > 0) {
        hadMarked = YES;
    }
    os_unfair_lock_unlock(&g_mac_lock);

    self->ime_handled_keydown = NO;
    self->ime_did_command = NO;
    BOOL ctxHandled = NO;
    if (!(mods & (JOYEER_UI_MOD_CTRL | JOYEER_UI_MOD_META)) && (imeActive || hadMarked)) {
        ctxHandled = [[self inputContext] handleEvent:event];
    }

    // Forward KeyDown for shortcuts, navigation/editing commands, or when IME did not consume the key.
    if (!hadMarked && ((mods & (JOYEER_UI_MOD_CTRL | JOYEER_UI_MOD_META)) ||
        (!self->ime_handled_keydown && (self->ime_did_command || !ctxHandled)))) {
        os_unfair_lock_lock(&g_mac_lock);
        mac_push_event_locked(win, JOYEER_UI_EVENT_KEY_DOWN, mods, 0.0f, 0.0f, kc, event.isARepeat ? 1u : 0u);
        os_unfair_lock_unlock(&g_mac_lock);
    }
}
- (void)keyUp:(NSEvent*)event {
    uint32_t kc = mac_normalize_keycode(event);
    os_unfair_lock_lock(&g_mac_lock);
    mac_push_event_locked(win, JOYEER_UI_EVENT_KEY_UP, mac_modifiers(event.modifierFlags), 0.0f, 0.0f, kc, 0);
    os_unfair_lock_unlock(&g_mac_lock);
}

// ---- NSTextInputClient ----

- (void)doCommandBySelector:(SEL)selector {
    (void)selector;
    self->ime_did_command = YES;
    // Let keyDown emit normalized KEY_DOWN for navigation/control keys.
}

- (void)insertText:(id)string replacementRange:(NSRange)replacementRange {
    (void)replacementRange;
    NSString* text = [string isKindOfClass:[NSAttributedString class]]
        ? [(NSAttributedString*)string string]
        : (NSString*)string;
    [self clearMarkedTextLocal];
    if (!text || text.length == 0) {
        os_unfair_lock_lock(&g_mac_lock);
        if (win && win->ime_preedit_len > 0) {
            win->ime_preedit_len = 0;
            win->ime_preedit_cursor = 0;
            mac_push_event_locked(win, JOYEER_UI_EVENT_IME_PREEDIT, 0, 0.0f, 0.0f, 0, 0);
        }
        os_unfair_lock_unlock(&g_mac_lock);
        return;
    }
    self->ime_handled_keydown = YES;
    NSData* utf8 = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (!utf8 || utf8.length == 0) return;
    uint32_t len = (uint32_t)(utf8.length < JOYEER_UI_IME_BUF_CAP ? utf8.length : JOYEER_UI_IME_BUF_CAP);
    os_unfair_lock_lock(&g_mac_lock);
    if (win) {
        if (win->ime_preedit_len > 0) {
            win->ime_preedit_len = 0;
            win->ime_preedit_cursor = 0;
            mac_push_event_locked(win, JOYEER_UI_EVENT_IME_PREEDIT, 0, 0.0f, 0.0f, 0, 0);
        }
        if (win->ime_commit_count == JOYEER_UI_IME_COMMIT_QUEUE_CAP) {
            win->ime_commit_head = (win->ime_commit_head + 1u) % JOYEER_UI_IME_COMMIT_QUEUE_CAP;
            win->ime_commit_count -= 1u;
        }
        uint32_t idx = (win->ime_commit_head + win->ime_commit_count) % JOYEER_UI_IME_COMMIT_QUEUE_CAP;
        memcpy(win->ime_commits[idx], utf8.bytes, len);
        win->ime_commit_lens[idx] = len;
        win->ime_commit_count += 1u;
        mac_push_event_locked(win, JOYEER_UI_EVENT_IME_COMMIT, 0, 0.0f, 0.0f, len, 0);
    }
    os_unfair_lock_unlock(&g_mac_lock);
}

- (void)setMarkedText:(id)string selectedRange:(NSRange)selectedRange replacementRange:(NSRange)replacementRange {
    (void)replacementRange;
    NSString* text = [string isKindOfClass:[NSAttributedString class]]
        ? [(NSAttributedString*)string string]
        : (NSString*)string;
    self->ime_handled_keydown = YES;
    [self->marked_text release];
    if (!text || text.length == 0) {
        self->marked_text = nil;
        self->marked_selected_range = NSMakeRange(0, 0);
    } else {
        self->marked_text = [text copy];
        NSUInteger loc = selectedRange.location <= text.length ? selectedRange.location : text.length;
        NSUInteger maxLen = text.length - loc;
        NSUInteger selLen = selectedRange.length <= maxLen ? selectedRange.length : maxLen;
        self->marked_selected_range = NSMakeRange(loc, selLen);
    }
    os_unfair_lock_lock(&g_mac_lock);
    if (win) {
        if (!self->marked_text || self->marked_text.length == 0) {
            win->ime_preedit_len = 0;
            win->ime_preedit_cursor = 0;
        } else {
            NSData* utf8 = [self->marked_text dataUsingEncoding:NSUTF8StringEncoding];
            uint32_t len = utf8 ? (uint32_t)(utf8.length < JOYEER_UI_IME_BUF_CAP ? utf8.length : JOYEER_UI_IME_BUF_CAP) : 0u;
            if (len > 0) memcpy(win->ime_preedit, utf8.bytes, len);
            win->ime_preedit_len = len;
            NSUInteger prefixChars = self->marked_selected_range.location;
            NSData* prefixUtf8 = [[self->marked_text substringToIndex:prefixChars] dataUsingEncoding:NSUTF8StringEncoding];
            win->ime_preedit_cursor = prefixUtf8 ? (uint32_t)(prefixUtf8.length <= len ? prefixUtf8.length : len) : len;
        }
        mac_push_event_locked(win, JOYEER_UI_EVENT_IME_PREEDIT, 0, 0.0f, 0.0f,
            win->ime_preedit_len, win->ime_preedit_cursor);
    }
    os_unfair_lock_unlock(&g_mac_lock);
}

- (void)unmarkText {
    [self clearMarkedTextLocal];
    os_unfair_lock_lock(&g_mac_lock);
    if (win && win->ime_preedit_len > 0) {
        win->ime_preedit_len = 0;
        win->ime_preedit_cursor = 0;
        mac_push_event_locked(win, JOYEER_UI_EVENT_IME_PREEDIT, 0, 0.0f, 0.0f, 0, 0);
    }
    os_unfair_lock_unlock(&g_mac_lock);
}

- (BOOL)hasMarkedText {
    return self->marked_text != nil && self->marked_text.length > 0;
}

- (NSRange)markedRange {
    if (self->marked_text && self->marked_text.length > 0) {
        return NSMakeRange(0, self->marked_text.length);
    }
    return NSMakeRange(NSNotFound, 0);
}

- (NSRange)selectedRange {
    if (self->marked_text && self->marked_text.length > 0) {
        return self->marked_selected_range;
    }
    return NSMakeRange(0, 0);
}

- (NSArray<NSAttributedStringKey>*)validAttributesForMarkedText {
    return @[
        NSMarkedClauseSegmentAttributeName,
        NSGlyphInfoAttributeName,
        NSUnderlineStyleAttributeName,
        NSUnderlineColorAttributeName,
    ];
}

- (NSAttributedString*)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actualRange {
    if (self->marked_text && self->marked_text.length > 0) {
        NSRange full = NSMakeRange(0, self->marked_text.length);
        NSRange inter = NSIntersectionRange(range, full);
        if (inter.length > 0) {
            if (actualRange) *actualRange = inter;
            NSString* sub = [self->marked_text substringWithRange:inter];
            return [[[NSAttributedString alloc] initWithString:sub] autorelease];
        }
    }
    if (actualRange) *actualRange = NSMakeRange(NSNotFound, 0);
    return nil;
}

- (NSUInteger)characterIndexForPoint:(NSPoint)point {
    (void)point;
    return 0;
}

- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actualRange {
    if (actualRange) *actualRange = range;
    NSRect localRect = NSMakeRect(0, 0, 1, 18);
    os_unfair_lock_lock(&g_mac_lock);
    if (win && win->ime_h > 0.0f) {
        localRect = NSMakeRect(win->ime_x, win->ime_y, win->ime_w > 1.0f ? win->ime_w : 1.0f, win->ime_h);
    }
    os_unfair_lock_unlock(&g_mac_lock);
    NSRect winRect = [self convertRect:localRect toView:nil];
    return self.window ? [self.window convertRectToScreen:winRect] : winRect;
}

// ---- NSAccessibility (allows macOS and third-party IMEs to recognize focused text inputs) ----

- (BOOL)isAccessibilityElement {
    return YES;
}

- (NSAccessibilityRole)accessibilityRole {
    BOOL textFocused = NO;
    os_unfair_lock_lock(&g_mac_lock);
    textFocused = (win && win->ime_h > 0.0f);
    os_unfair_lock_unlock(&g_mac_lock);
    return textFocused ? NSAccessibilityTextAreaRole : NSAccessibilityGroupRole;
}

- (id)accessibilityFocusedUIElement {
    return self;
}

- (BOOL)isAccessibilityFocused {
    return self.window && self.window.isKeyWindow && self.window.firstResponder == self;
}

- (NSString*)accessibilityValue {
    return self->marked_text ? self->marked_text : @"";
}

- (NSInteger)accessibilityNumberOfCharacters {
    return (NSInteger)(self->marked_text ? self->marked_text.length : 0);
}

- (NSRange)accessibilitySelectedTextRange {
    return [self selectedRange];
}

- (NSRange)accessibilityVisibleCharacterRange {
    return NSMakeRange(0, self->marked_text ? self->marked_text.length : 0);
}

- (NSRect)accessibilityFrameForRange:(NSRange)range {
    return [self firstRectForCharacterRange:range actualRange:NULL];
}
@end

int64_t joyeer_ui_window_create(
    const uint8_t* title_utf8, int64_t title_len,
    int32_t logical_width, int32_t logical_height,
    uint32_t flags) {
    if (logical_width <= 0 || logical_height <= 0 || title_len < 0 || (title_len > 0 && !title_utf8)) {
        return 0;
    }

    @autoreleasepool {
        if (!joyeer_ui_internal_metal_acquire()) return 0;

        JoyeerUiAppleWindow* win = (JoyeerUiAppleWindow*)calloc(1, sizeof(JoyeerUiAppleWindow));
        if (!win) {
            joyeer_ui_internal_metal_release();
            return 0;
        }
        win->flags = flags;
        win->logical_width = (uint32_t)logical_width;
        win->logical_height = (uint32_t)logical_height;
        win->dpi_scale = 2.0f;
        if ((flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
            win->titlebar_height = 40.0f;
            win->titlebar_left_inset = 78.0f;
            win->titlebar_right_inset = 0.0f;
        }

        if ((flags & JOYEER_UI_WINDOW_HIDDEN) == 0) {
            static bool g_mac_app_launched = false;
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            if (!g_mac_app_launched) {
                [NSApp finishLaunching];
                g_mac_app_launched = true;
            }

            NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                NSWindowStyleMaskMiniaturizable;
            if (flags & JOYEER_UI_WINDOW_RESIZABLE) style |= NSWindowStyleMaskResizable;
            if (flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) style |= NSWindowStyleMaskFullSizeContentView;

            NSRect frame = NSMakeRect(0, 0, logical_width, logical_height);
            NSWindow* nswin = [[NSWindow alloc] initWithContentRect:frame
                                                          styleMask:style
                                                            backing:NSBackingStoreBuffered
                                                              defer:NO];
            if (!nswin) {
                free(win);
                joyeer_ui_internal_metal_release();
                return 0;
            }
            NSString* nsTitle = (title_utf8 && title_len > 0)
                ? [[[NSString alloc] initWithBytes:title_utf8 length:(NSUInteger)title_len
                                          encoding:NSUTF8StringEncoding] autorelease]
                : @"Joyeer";
            [nswin setTitle:nsTitle ? nsTitle : @"Joyeer"];
            [nswin setAcceptsMouseMovedEvents:YES];

            if ((flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0) {
                [nswin setTitlebarAppearsTransparent:YES];
                [nswin setTitleVisibility:NSWindowTitleHidden];
                NSToolbar* toolbar = [[[NSToolbar alloc] initWithIdentifier:@"JoyeerUnifiedToolbar"] autorelease];
                [toolbar setAllowsUserCustomization:NO];
                [nswin setToolbar:toolbar];
                if (@available(macOS 11.0, *)) {
                    [nswin setToolbarStyle:NSWindowToolbarStyleUnifiedCompact];
                    [nswin setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleNone];
                }
            }

            JoyeerMacView* view = [[JoyeerMacView alloc] initWithFrame:frame];
            view->win = win;
            view.wantsLayer = YES;
            view.layerContentsPlacement = NSViewLayerContentsPlacementTopLeft;
            CAMetalLayer* layer = (CAMetalLayer*)view.layer;
            CGFloat scale = nswin.backingScaleFactor > 0.0 ? nswin.backingScaleFactor : 2.0;
            layer.contentsScale = scale;
            layer.contentsGravity = kCAGravityTopLeft;
            win->dpi_scale = (float)scale;

            JoyeerMacWindowDelegate* delegate = [[JoyeerMacWindowDelegate alloc] init];
            delegate->win = win;
            [nswin setDelegate:delegate];
            [nswin setContentView:view];
            [nswin makeFirstResponder:view];
            [nswin center];
            [nswin makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];

            win->native_window = (void*)nswin;
            win->native_view = (void*)view;
            win->metal_layer = (void*)[layer retain];
            mac_refresh_titlebar_insets(win, nswin);
        }

        win->physical_width = (uint32_t)llround((double)win->logical_width * (double)win->dpi_scale);
        win->physical_height = (uint32_t)llround((double)win->logical_height * (double)win->dpi_scale);
        if (!joyeer_ui_internal_metal_window_attach(win)) {
            if (win->metal_layer) [(CAMetalLayer*)win->metal_layer release];
            if (win->native_window) [(NSWindow*)win->native_window close];
            free(win);
            joyeer_ui_internal_metal_release();
            return 0;
        }

        os_unfair_lock_lock(&g_mac_lock);
        int64_t handle = 0;
        for (uint32_t i = 0; i < JOYEER_UI_MAX_WINDOWS; ++i) {
            if (!g_mac_slots[i].occupied) {
                uint32_t gen = g_mac_slots[i].generation + 1u;
                if (gen == 0) gen = 1u;
                g_mac_slots[i].generation = gen;
                g_mac_slots[i].occupied = true;
                g_mac_slots[i].window = win;
                win->slot_index = i;
                win->generation = gen;
                handle = mac_encode_handle(i, gen);
                break;
            }
        }
        os_unfair_lock_unlock(&g_mac_lock);

        if (handle == 0) {
            joyeer_ui_internal_metal_window_detach(win);
            if (win->metal_layer) [(CAMetalLayer*)win->metal_layer release];
            if (win->native_window) [(NSWindow*)win->native_window close];
            free(win);
            joyeer_ui_internal_metal_release();
        }
        return handle;
    }
}

static bool g_mac_live_resizing = false;
static JoyeerUiAppleWindow* g_mac_resize_win = NULL;
static uint32_t g_mac_resize_edges = 0;
static NSPoint g_mac_resize_start_mouse;
static NSRect g_mac_resize_start_frame;

// Edge bitmask: 1=right, 2=left, 4=top, 8=bottom.
static uint32_t mac_detect_resize_edges(NSWindow* nswin, NSPoint loc) {
    if (!nswin) return 0;
    if ((nswin.styleMask & NSWindowStyleMaskResizable) == 0) return 0;
    if ((nswin.styleMask & NSWindowStyleMaskFullScreen) != 0) return 0;
    NSRect frame = nswin.frame;
    CGFloat w = frame.size.width;
    CGFloat h = frame.size.height;
    const CGFloat edge = 7.0;
    const CGFloat corner = 16.0;
    // Exclude traffic-light buttons in the top-left titlebar.
    if (mac_is_on_traffic_lights(nswin, loc)) {
        return 0;
    }
    uint32_t mask = 0;
    if (loc.x <= edge) mask |= 2u;
    else if (loc.x >= w - edge) mask |= 1u;
    if (loc.y <= edge) mask |= 8u;
    else if (loc.y >= h - 5.0) mask |= 4u;
    if (mask != 0) {
        if (loc.x <= corner) mask |= 2u;
        else if (loc.x >= w - corner) mask |= 1u;
        if (loc.y <= corner) mask |= 8u;
        else if (loc.y >= h - corner) mask |= 4u;
    }
    return mask;
}

static void mac_apply_live_resize(void) {
    if (!g_mac_live_resizing || !g_mac_resize_win || !g_mac_resize_win->native_window) return;
    NSWindow* nswin = (NSWindow*)g_mac_resize_win->native_window;
    NSPoint cur = [NSEvent mouseLocation];
    CGFloat dx = cur.x - g_mac_resize_start_mouse.x;
    CGFloat dy = cur.y - g_mac_resize_start_mouse.y;
    NSRect f = g_mac_resize_start_frame;
    CGFloat minW = nswin.minSize.width > 240.0 ? nswin.minSize.width : 240.0;
    CGFloat minH = nswin.minSize.height > 180.0 ? nswin.minSize.height : 180.0;

    if (g_mac_resize_edges & 1u) {
        CGFloat nw = f.size.width + dx;
        if (nw < minW) nw = minW;
        f.size.width = nw;
    }
    if (g_mac_resize_edges & 2u) {
        CGFloat nw = f.size.width - dx;
        if (nw < minW) nw = minW;
        f.origin.x = f.origin.x + (f.size.width - nw);
        f.size.width = nw;
    }
    if (g_mac_resize_edges & 4u) {
        CGFloat nh = f.size.height + dy;
        if (nh < minH) nh = minH;
        f.size.height = nh;
    }
    if (g_mac_resize_edges & 8u) {
        CGFloat nh = f.size.height - dy;
        if (nh < minH) nh = minH;
        f.origin.y = f.origin.y + (f.size.height - nh);
        f.size.height = nh;
    }
    [nswin setFrame:f display:NO];
}

// Dispatches one NSEvent while intercepting window-border drags non-modally so
// Joyeer re-layouts and re-renders on every resize tick instead of blocking inside
// AppKit's modal resize loop until mouse-up.
static bool mac_dispatch_event(NSEvent* ev) {
    if (!ev) return false;
    if (g_mac_live_resizing) {
        if (ev.type == NSEventTypeLeftMouseDragged) {
            NSEvent* nextDrag = nil;
            while ((nextDrag = [NSApp nextEventMatchingMask:NSEventMaskLeftMouseDragged
                                                  untilDate:[NSDate distantPast]
                                                     inMode:NSDefaultRunLoopMode
                                                    dequeue:YES]) != nil) {
                ev = nextDrag;
            }
            mac_apply_live_resize();
            return true;
        }
        if (ev.type == NSEventTypeLeftMouseUp || ([NSEvent pressedMouseButtons] & 1u) == 0) {
            g_mac_live_resizing = false;
            g_mac_resize_win = NULL;
            g_mac_resize_edges = 0;
            return true;
        }
        return false;
    }
    if ((ev.type == NSEventTypeLeftMouseDown || ev.type == NSEventTypeLeftMouseUp) && ev.window != nil) {
        NSWindow* targetNsWin = ev.window;
        JoyeerUiAppleWindow* targetWin = NULL;
        os_unfair_lock_lock(&g_mac_lock);
        for (uint32_t i = 0; i < JOYEER_UI_MAX_WINDOWS; ++i) {
            if (g_mac_slots[i].occupied && g_mac_slots[i].window &&
                g_mac_slots[i].window->native_window == (void*)targetNsWin) {
                targetWin = g_mac_slots[i].window;
                break;
            }
        }
        os_unfair_lock_unlock(&g_mac_lock);
        if (targetWin) {
            if (ev.type == NSEventTypeLeftMouseDown) {
                uint32_t edges = mac_detect_resize_edges(targetNsWin, ev.locationInWindow);
                if (edges != 0) {
                    g_mac_live_resizing = true;
                    g_mac_resize_win = targetWin;
                    g_mac_resize_edges = edges;
                    g_mac_resize_start_mouse = [NSEvent mouseLocation];
                    g_mac_resize_start_frame = targetNsWin.frame;
                    return false;
                }
            }
            if ((targetWin->flags & JOYEER_UI_WINDOW_CUSTOM_TITLEBAR) != 0 && targetWin->native_view) {
                JoyeerMacView* view = (JoyeerMacView*)targetWin->native_view;
                NSPoint pt = [view convertPoint:ev.locationInWindow fromView:nil];
                if (pt.y >= 0.0 && pt.y <= (CGFloat)targetWin->titlebar_height + 2.0 &&
                    !mac_is_on_traffic_lights(targetNsWin, ev.locationInWindow)) {
                    if (ev.type == NSEventTypeLeftMouseDown) {
                        if (!targetNsWin.isKeyWindow) {
                            [targetNsWin makeKeyAndOrderFront:nil];
                        }
                        if (targetWin->last_mouse_down_event) {
                            [(NSEvent*)targetWin->last_mouse_down_event release];
                        }
                        targetWin->last_mouse_down_event = (void*)[ev retain];
                        [view mouseDown:ev];
                    } else {
                        [view mouseUp:ev];
                    }
                    return false;
                }
            }
        }
    }
    [NSApp sendEvent:ev];
    return false;
}

void joyeer_ui_window_destroy(int64_t window) {
    uint32_t slot = 0, gen = 0;
    if (!mac_decode_handle(window, &slot, &gen)) return;

    JoyeerUiAppleWindow* victim = NULL;
    os_unfair_lock_lock(&g_mac_lock);
    if (g_mac_slots[slot].occupied && g_mac_slots[slot].generation == gen) {
        victim = g_mac_slots[slot].window;
        g_mac_slots[slot].occupied = false;
        g_mac_slots[slot].window = NULL;
    }
    os_unfair_lock_unlock(&g_mac_lock);

    if (!victim) return;
    if (victim == g_mac_resize_win) {
        g_mac_live_resizing = false;
        g_mac_resize_win = NULL;
        g_mac_resize_edges = 0;
    }
    @autoreleasepool {
        if (victim->last_mouse_down_event) {
            [(NSEvent*)victim->last_mouse_down_event release];
            victim->last_mouse_down_event = NULL;
        }
        joyeer_ui_internal_metal_window_detach(victim);
        if (victim->metal_layer) {
            [(CAMetalLayer*)victim->metal_layer release];
            victim->metal_layer = NULL;
        }
        if (victim->native_window) {
            NSWindow* nswin = (NSWindow*)victim->native_window;
            id<NSWindowDelegate> del = nswin.delegate;
            [nswin setDelegate:nil];
            [nswin close];
            [del release];
            [(NSView*)victim->native_view release];
            victim->native_window = NULL;
            victim->native_view = NULL;
        }
        free(victim);
        joyeer_ui_internal_metal_release();
    }
}

int32_t joyeer_ui_window_metrics(int64_t window, uint8_t* out_metrics_20b) {
    if (!out_metrics_20b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    mac_write_u32_le(out_metrics_20b + 0, win->logical_width);
    mac_write_u32_le(out_metrics_20b + 4, win->logical_height);
    mac_write_u32_le(out_metrics_20b + 8, win->physical_width);
    mac_write_u32_le(out_metrics_20b + 12, win->physical_height);
    mac_write_f32_le(out_metrics_20b + 16, win->dpi_scale);
    os_unfair_lock_unlock(&g_mac_lock);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_safe_area(int64_t window, uint8_t* out_insets_16b) {
    if (!out_insets_16b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    mac_write_f32_le(out_insets_16b + 0, win->safe_top);
    mac_write_f32_le(out_insets_16b + 4, win->safe_right);
    mac_write_f32_le(out_insets_16b + 8, win->safe_bottom);
    mac_write_f32_le(out_insets_16b + 12, win->safe_left);
    os_unfair_lock_unlock(&g_mac_lock);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_default_titlebar_insets(uint8_t* out_insets_12b) {
    if (!out_insets_12b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    mac_write_f32_le(out_insets_12b + 0, 40.0f);
    mac_write_f32_le(out_insets_12b + 4, 78.0f);
    mac_write_f32_le(out_insets_12b + 8, 0.0f);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_titlebar_insets(int64_t window, uint8_t* out_insets_12b) {
    if (!out_insets_12b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    mac_write_f32_le(out_insets_12b + 0, win->titlebar_height);
    mac_write_f32_le(out_insets_12b + 4, win->titlebar_left_inset);
    mac_write_f32_le(out_insets_12b + 8, win->titlebar_right_inset);
    os_unfair_lock_unlock(&g_mac_lock);
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_begin_drag(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    NSWindow* nswin = (NSWindow*)win->native_window;
    NSEvent* ev = (NSEvent*)win->last_mouse_down_event;
    if (ev) [ev retain];
    os_unfair_lock_unlock(&g_mac_lock);

    if (nswin && ev) {
        @autoreleasepool {
            if (([NSEvent pressedMouseButtons] & 1u) != 0) {
                [nswin performWindowDragWithEvent:ev];
            }
            [ev release];
        }
    } else if (ev) {
        [ev release];
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_toggle_maximize(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    NSWindow* nswin = (NSWindow*)win->native_window;
    os_unfair_lock_unlock(&g_mac_lock);

    if (nswin) {
        @autoreleasepool {
            [nswin performZoom:nil];
        }
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_minimize(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    bool hidden = (win->flags & JOYEER_UI_WINDOW_HIDDEN) != 0;
    NSWindow* nswin = (NSWindow*)win->native_window;
    os_unfair_lock_unlock(&g_mac_lock);

    if (nswin && !hidden) {
        @autoreleasepool {
            [nswin miniaturize:nil];
        }
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_is_maximized(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    NSWindow* nswin = (NSWindow*)win->native_window;
    os_unfair_lock_unlock(&g_mac_lock);

    if (nswin) {
        @autoreleasepool {
            return [nswin isZoomed] ? 1 : 0;
        }
    }
    return 0;
}

int32_t joyeer_ui_window_wait_events(int64_t window, int32_t timeout_ms) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    if (win->event_count > 0 || win->task_count > 0) {
        os_unfair_lock_unlock(&g_mac_lock);
        return 1;
    }
    const bool hidden = (win->flags & JOYEER_UI_WINDOW_HIDDEN) != 0;
    os_unfair_lock_unlock(&g_mac_lock);

    @autoreleasepool {
        if (hidden) {
            // Headless/hidden test window: wait on CFRunLoop so wake_up's CFRunLoopWakeUp wakes immediately.
            CFTimeInterval secs = (timeout_ms < 0) ? 1e9 : ((double)timeout_ms / 1000.0);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, secs, true);
        } else {
            NSDate* until = (timeout_ms < 0)
                ? [NSDate distantFuture]
                : (timeout_ms == 0
                    ? [NSDate distantPast]
                    : [NSDate dateWithTimeIntervalSinceNow:(double)timeout_ms / 1000.0]);
            NSEvent* ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                             untilDate:until
                                                inMode:NSDefaultRunLoopMode
                                               dequeue:YES];
            if (ev) {
                if (!mac_dispatch_event(ev)) {
                    while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                    untilDate:[NSDate distantPast]
                                                       inMode:NSDefaultRunLoopMode
                                                      dequeue:YES]) != nil) {
                        if (mac_dispatch_event(ev)) {
                            break;
                        }
                    }
                }
            }
        }
    }

    os_unfair_lock_lock(&g_mac_lock);
    win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    int32_t ready = (win->event_count > 0 || win->task_count > 0) ? 1 : 0;
    os_unfair_lock_unlock(&g_mac_lock);
    return ready;
}

int32_t joyeer_ui_window_poll_event(int64_t window, uint8_t* out_event_32b) {
    if (!out_event_32b) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    if (win->event_count == 0) {
        os_unfair_lock_unlock(&g_mac_lock);
        return 0;
    }
    memcpy(out_event_32b, win->events[win->event_head].bytes, JOYEER_UI_EVENT_BYTES);
    win->event_head = (win->event_head + 1u) % JOYEER_UI_EVENT_QUEUE_CAP;
    win->event_count -= 1u;
    os_unfair_lock_unlock(&g_mac_lock);
    return 1;
}

int32_t joyeer_ui_window_wake_up(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    if (!win->wake_pending) {
        win->wake_pending = true;
        mac_push_event_locked(win, JOYEER_UI_EVENT_WAKE_UP, 0, 0.0f, 0.0f, 0, 0);
        win->wake_pending = false;
    }
    const bool hidden = (win->flags & JOYEER_UI_WINDOW_HIDDEN) != 0;
    os_unfair_lock_unlock(&g_mac_lock);

    if (hidden) {
        CFRunLoopStop(CFRunLoopGetMain());
        CFRunLoopWakeUp(CFRunLoopGetMain());
    } else {
        dispatch_async(dispatch_get_main_queue(), ^{
            NSEvent* wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                               location:NSZeroPoint
                                          modifierFlags:0
                                              timestamp:0
                                           windowNumber:0
                                                context:nil
                                                subtype:0
                                                  data1:0
                                                  data2:0];
            [NSApp postEvent:wake atStart:YES];
        });
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_complete_task(int64_t window, int64_t task_id) {
    if (task_id <= 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    if (win->task_count < JOYEER_UI_TASK_QUEUE_CAP) {
        uint32_t idx = (win->task_head + win->task_count) % JOYEER_UI_TASK_QUEUE_CAP;
        win->completed_tasks[idx] = task_id;
        win->task_count += 1u;
    }
    os_unfair_lock_unlock(&g_mac_lock);
    return joyeer_ui_window_wake_up(window);
}

int64_t joyeer_ui_window_poll_completed_task(int64_t window) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    if (win->task_count == 0) {
        os_unfair_lock_unlock(&g_mac_lock);
        return 0;
    }
    int64_t id = win->completed_tasks[win->task_head];
    win->task_head = (win->task_head + 1u) % JOYEER_UI_TASK_QUEUE_CAP;
    win->task_count -= 1u;
    os_unfair_lock_unlock(&g_mac_lock);
    return id;
}

int32_t joyeer_ui_window_set_ime_rect(
    int64_t window, float x, float y, float width, float height) {
    bool hidden = false;
    bool was_active = false;
    bool now_active = (height > 0.0f);
    bool changed = false;
    NSWindow* nswin = nil;
    JoyeerMacView* view = nil;

    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    hidden = (win->flags & JOYEER_UI_WINDOW_HIDDEN) != 0;
    was_active = (win->ime_h > 0.0f);
    nswin = (NSWindow*)win->native_window;
    view = (JoyeerMacView*)win->native_view;
    if (now_active) {
        changed = (win->ime_x != x || win->ime_y != y || win->ime_w != width || win->ime_h != height);
        win->ime_x = x;
        win->ime_y = y;
        win->ime_w = width;
        win->ime_h = height;
    } else {
        changed = was_active;
        win->ime_x = 0.0f;
        win->ime_y = 0.0f;
        win->ime_w = 0.0f;
        win->ime_h = 0.0f;
        win->ime_preedit_len = 0;
        win->ime_preedit_cursor = 0;
    }
    os_unfair_lock_unlock(&g_mac_lock);

    if (!hidden && view && [NSThread isMainThread]) {
        @autoreleasepool {
            if (now_active) {
                if (nswin && nswin.firstResponder != view) {
                    [nswin makeFirstResponder:view];
                }
                if (!was_active && nswin && nswin.isKeyWindow) {
                    [[view inputContext] activate];
                }
                if (!was_active || changed) {
                    [[view inputContext] invalidateCharacterCoordinates];
                }
                if (!was_active) {
                    NSAccessibilityPostNotification(view, NSAccessibilityFocusedUIElementChangedNotification);
                } else if (changed) {
                    NSAccessibilityPostNotification(view, NSAccessibilitySelectedTextChangedNotification);
                }
            } else if (was_active) {
                [[view inputContext] discardMarkedText];
                [view clearMarkedTextLocal];
                NSAccessibilityPostNotification(view, NSAccessibilityFocusedUIElementChangedNotification);
            }
        }
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_window_ime_text(
    int64_t window, uint32_t kind, uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    uint32_t len = 0u;
    if (kind == JOYEER_UI_IME_TEXT_COMMIT) {
        if (win->ime_commit_count > 0) {
            uint32_t idx = win->ime_commit_head;
            len = win->ime_commit_lens[idx];
            if (out_utf8 && out_cap > 0 && (int32_t)len <= out_cap) {
                if (len > 0) memcpy(out_utf8, win->ime_commits[idx], len);
                win->ime_commit_head = (win->ime_commit_head + 1u) % JOYEER_UI_IME_COMMIT_QUEUE_CAP;
                win->ime_commit_count -= 1u;
            }
        }
    } else {
        len = win->ime_preedit_len;
        if (len > 0 && out_utf8 && (int32_t)len <= out_cap) {
            memcpy(out_utf8, win->ime_preedit, len);
        }
    }
    os_unfair_lock_unlock(&g_mac_lock);
    return (int32_t)len;
}

int32_t joyeer_ui_window_set_cursor(int64_t window, uint32_t cursor_kind) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    if (!win) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_ERR_INVALID_HANDLE;
    }
    bool hidden = (win->flags & JOYEER_UI_WINDOW_HIDDEN) != 0;
    if (win->cursor_kind == cursor_kind) {
        os_unfair_lock_unlock(&g_mac_lock);
        return JOYEER_UI_OK;
    }
    win->cursor_kind = cursor_kind;
    os_unfair_lock_unlock(&g_mac_lock);

    if (!hidden) {
        @autoreleasepool {
            NSCursor* cur = [NSCursor arrowCursor];
            if (cursor_kind == JOYEER_UI_CURSOR_POINTER) cur = [NSCursor pointingHandCursor];
            else if (cursor_kind == JOYEER_UI_CURSOR_IBEAM) cur = [NSCursor IBeamCursor];
            else if (cursor_kind == JOYEER_UI_CURSOR_COL_RESIZE) cur = [NSCursor resizeLeftRightCursor];
            [cur set];
        }
    }
    return JOYEER_UI_OK;
}

int32_t joyeer_ui_clipboard_read(uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    @autoreleasepool {
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        NSString* str = [pb stringForType:NSPasteboardTypeString];
        if (!str || str.length == 0) return 0;
        NSData* data = [str dataUsingEncoding:NSUTF8StringEncoding];
        if (!data || data.length == 0) return 0;
        int32_t len = (int32_t)data.length;
        if (out_utf8 && len <= out_cap) {
            memcpy(out_utf8, data.bytes, (size_t)len);
        }
        return len;
    }
}

int32_t joyeer_ui_clipboard_write(const uint8_t* text_utf8, int64_t text_len) {
    if (text_len < 0 || (text_len > 0 && !text_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    @autoreleasepool {
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        NSString* str = (text_len > 0)
            ? [[[NSString alloc] initWithBytes:text_utf8 length:(NSUInteger)text_len
                                      encoding:NSUTF8StringEncoding] autorelease]
            : @"";
        if (!str) return JOYEER_UI_ERR_INVALID_ARGUMENT;
        return [pb setString:str forType:NSPasteboardTypeString] ? JOYEER_UI_OK : JOYEER_UI_ERR_PLATFORM;
    }
}

int32_t joyeer_ui_open_url(const uint8_t* url_utf8, int64_t url_len) {
    if (url_len <= 0 || !url_utf8) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    @autoreleasepool {
        NSString* str = [[[NSString alloc] initWithBytes:url_utf8 length:(NSUInteger)url_len
                                                encoding:NSUTF8StringEncoding] autorelease];
        if (!str) return JOYEER_UI_ERR_INVALID_ARGUMENT;
        NSURL* url = [NSURL URLWithString:str];
        if (!url) return JOYEER_UI_ERR_INVALID_ARGUMENT;
        NSString* scheme = url.scheme.lowercaseString;
        if (![scheme isEqualToString:@"https"] && ![scheme isEqualToString:@"http"]) {
            return JOYEER_UI_ERR_INVALID_ARGUMENT;
        }
        return [[NSWorkspace sharedWorkspace] openURL:url] ? JOYEER_UI_OK : JOYEER_UI_ERR_PLATFORM;
    }
}

static uint8_t* g_mac_dialog_cache = NULL;
static int32_t g_mac_dialog_cache_len = 0;

static void mac_dialog_clear_cache(void) {
    os_unfair_lock_lock(&g_mac_lock);
    free(g_mac_dialog_cache);
    g_mac_dialog_cache = NULL;
    g_mac_dialog_cache_len = 0;
    os_unfair_lock_unlock(&g_mac_lock);
}

static NSString* mac_nsstring_from_utf8(const uint8_t* bytes, int64_t len) {
    if (!bytes || len <= 0) return nil;
    return [[[NSString alloc] initWithBytes:bytes
                                     length:(NSUInteger)len
                                   encoding:NSUTF8StringEncoding] autorelease];
}

static void mac_apply_dialog_filters(NSSavePanel* panel, NSString* filtersStr) {
    if (!filtersStr || filtersStr.length == 0) return;
    NSMutableArray* exts = [NSMutableArray array];
    BOOL allowAll = NO;
    NSArray* lines = [filtersStr componentsSeparatedByString:@"\n"];
    for (NSString* line in lines) {
        if (line.length == 0) continue;
        NSRange tab = [line rangeOfString:@"\t"];
        NSString* extList = (tab.location != NSNotFound)
            ? [line substringFromIndex:(tab.location + 1)]
            : line;
        NSArray* parts = [extList componentsSeparatedByString:@","];
        for (NSString* raw in parts) {
            NSString* ext = [raw stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
            if ([ext hasPrefix:@"."]) ext = [ext substringFromIndex:1];
            if (ext.length == 0) continue;
            if ([ext isEqualToString:@"*"]) {
                allowAll = YES;
                break;
            }
            if (![exts containsObject:ext]) {
                [exts addObject:ext];
            }
        }
        if (allowAll) break;
    }
    if (allowAll || exts.count == 0) return;
    if (@available(macOS 11.0, *)) {
        NSMutableArray<UTType*>* types = [NSMutableArray arrayWithCapacity:exts.count];
        for (NSString* ext in exts) {
            UTType* t = [UTType typeWithFilenameExtension:ext];
            if (t) [types addObject:t];
        }
        if (types.count > 0) {
            [panel setAllowedContentTypes:types];
        }
    }
}

static int32_t mac_run_dialog_file_main(
    uint32_t kind,
    NSString* titleStr,
    NSString* defaultPathStr,
    NSString* defaultNameStr,
    NSString* filtersStr,
    uint8_t* out_utf8,
    int32_t out_cap) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSWindow* prevKey = [NSApp keyWindow];
        if (!prevKey) prevKey = [NSApp mainWindow];

        NSSavePanel* panel = nil;
        NSOpenPanel* openPanel = nil;
        if (kind == JOYEER_UI_DIALOG_SAVE_FILE) {
            panel = [NSSavePanel savePanel];
            [panel setCanCreateDirectories:YES];
            if (defaultNameStr && defaultNameStr.length > 0) {
                [panel setNameFieldStringValue:defaultNameStr];
            }
            mac_apply_dialog_filters(panel, filtersStr);
        } else {
            openPanel = [NSOpenPanel openPanel];
            panel = openPanel;
            if (kind == JOYEER_UI_DIALOG_OPEN_FOLDER) {
                [openPanel setCanChooseFiles:NO];
                [openPanel setCanChooseDirectories:YES];
                [openPanel setAllowsMultipleSelection:NO];
                [openPanel setCanCreateDirectories:YES];
            } else {
                [openPanel setCanChooseFiles:YES];
                [openPanel setCanChooseDirectories:NO];
                [openPanel setAllowsMultipleSelection:(kind == JOYEER_UI_DIALOG_OPEN_FILES)];
                mac_apply_dialog_filters(panel, filtersStr);
            }
        }

        if (titleStr && titleStr.length > 0) {
            [panel setTitle:titleStr];
            [panel setMessage:titleStr];
        }

        if (defaultPathStr && defaultPathStr.length > 0) {
            BOOL isDir = NO;
            if ([[NSFileManager defaultManager] fileExistsAtPath:defaultPathStr isDirectory:&isDir]) {
                NSString* dirPath = isDir ? defaultPathStr : [defaultPathStr stringByDeletingLastPathComponent];
                if (dirPath && dirPath.length > 0) {
                    [panel setDirectoryURL:[NSURL fileURLWithPath:dirPath isDirectory:YES]];
                }
            }
        }

        [NSApp activateIgnoringOtherApps:YES];
        NSModalResponse resp = [panel runModal];
        if (prevKey) {
            [prevKey makeKeyAndOrderFront:nil];
        }
        if (resp != NSModalResponseOK) {
            return 0;
        }

        NSMutableData* packed = [NSMutableData data];
        if (openPanel && kind == JOYEER_UI_DIALOG_OPEN_FILES) {
            NSArray<NSURL*>* urls = [openPanel URLs];
            for (NSUInteger i = 0; i < urls.count; ++i) {
                NSString* p = urls[i].path;
                if (!p || p.length == 0) continue;
                NSData* utf8 = [p dataUsingEncoding:NSUTF8StringEncoding];
                if (!utf8 || utf8.length == 0) continue;
                if (packed.length > 0) {
                    uint8_t nul = 0;
                    [packed appendBytes:&nul length:1];
                }
                [packed appendData:utf8];
            }
        } else {
            NSString* p = panel.URL.path;
            if (p && p.length > 0) {
                NSData* utf8 = [p dataUsingEncoding:NSUTF8StringEncoding];
                if (utf8 && utf8.length > 0) {
                    [packed appendData:utf8];
                }
            }
        }

        if (packed.length == 0) return 0;
        if (packed.length > (NSUInteger)INT32_MAX) return JOYEER_UI_ERR_PLATFORM;
        int32_t totalLen = (int32_t)packed.length;

        if (out_utf8 && totalLen <= out_cap) {
            memcpy(out_utf8, packed.bytes, (size_t)totalLen);
            return totalLen;
        }

        uint8_t* copy = (uint8_t*)malloc((size_t)totalLen);
        if (!copy) return JOYEER_UI_ERR_PLATFORM;
        memcpy(copy, packed.bytes, (size_t)totalLen);
        os_unfair_lock_lock(&g_mac_lock);
        free(g_mac_dialog_cache);
        g_mac_dialog_cache = copy;
        g_mac_dialog_cache_len = totalLen;
        os_unfair_lock_unlock(&g_mac_lock);
        return totalLen;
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

    mac_dialog_clear_cache();

    @autoreleasepool {
        NSString* titleStr = mac_nsstring_from_utf8(title_utf8, title_len);
        NSString* defaultPathStr = mac_nsstring_from_utf8(default_path_utf8, default_path_len);
        NSString* defaultNameStr = mac_nsstring_from_utf8(default_name_utf8, default_name_len);
        NSString* filtersStr = mac_nsstring_from_utf8(filters_utf8, filters_len);

        if ([NSThread isMainThread]) {
            return mac_run_dialog_file_main(
                kind, titleStr, defaultPathStr, defaultNameStr, filtersStr, out_utf8, out_cap);
        }
        __block int32_t result = JOYEER_UI_ERR_PLATFORM;
        dispatch_sync(dispatch_get_main_queue(), ^{
            result = mac_run_dialog_file_main(
                kind, titleStr, defaultPathStr, defaultNameStr, filtersStr, out_utf8, out_cap);
        });
        return result;
    }
}

int32_t joyeer_ui_dialog_read_result(uint8_t* out_utf8, int32_t out_cap) {
    if (out_cap < 0 || (out_cap > 0 && !out_utf8)) return JOYEER_UI_ERR_INVALID_ARGUMENT;
    os_unfair_lock_lock(&g_mac_lock);
    int32_t len = g_mac_dialog_cache_len;
    if (len > 0 && g_mac_dialog_cache && out_utf8 && len <= out_cap) {
        memcpy(out_utf8, g_mac_dialog_cache, (size_t)len);
        free(g_mac_dialog_cache);
        g_mac_dialog_cache = NULL;
        g_mac_dialog_cache_len = 0;
    }
    os_unfair_lock_unlock(&g_mac_lock);
    return len;
}

static int32_t mac_run_dialog_alert_main(
    uint32_t level,
    uint32_t buttons,
    NSString* titleStr,
    NSString* messageStr) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSWindow* prevKey = [NSApp keyWindow];
        if (!prevKey) prevKey = [NSApp mainWindow];

        NSAlert* alert = [[[NSAlert alloc] init] autorelease];
        if (level == JOYEER_UI_ALERT_WARNING) {
            [alert setAlertStyle:NSAlertStyleWarning];
        } else if (level == JOYEER_UI_ALERT_ERROR) {
            [alert setAlertStyle:NSAlertStyleCritical];
        } else {
            [alert setAlertStyle:NSAlertStyleInformational];
        }
        [alert setMessageText:(titleStr ? titleStr : @"")];
        [alert setInformativeText:(messageStr ? messageStr : @"")];

        if (buttons == JOYEER_UI_ALERT_BUTTONS_OK_CANCEL) {
            [alert addButtonWithTitle:@"OK"];
            [alert addButtonWithTitle:@"Cancel"];
        } else if (buttons == JOYEER_UI_ALERT_BUTTONS_YES_NO) {
            [alert addButtonWithTitle:@"Yes"];
            [alert addButtonWithTitle:@"No"];
        } else {
            [alert addButtonWithTitle:@"OK"];
        }

        [NSApp activateIgnoringOtherApps:YES];
        NSModalResponse resp = [alert runModal];
        if (prevKey) {
            [prevKey makeKeyAndOrderFront:nil];
        }

        if (buttons == JOYEER_UI_ALERT_BUTTONS_OK_CANCEL) {
            return (resp == NSAlertFirstButtonReturn)
                ? JOYEER_UI_ALERT_RESPONSE_OK
                : JOYEER_UI_ALERT_RESPONSE_CANCEL;
        }
        if (buttons == JOYEER_UI_ALERT_BUTTONS_YES_NO) {
            return (resp == NSAlertFirstButtonReturn)
                ? JOYEER_UI_ALERT_RESPONSE_YES
                : JOYEER_UI_ALERT_RESPONSE_NO;
        }
        return JOYEER_UI_ALERT_RESPONSE_OK;
    }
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

    @autoreleasepool {
        NSString* titleStr = mac_nsstring_from_utf8(title_utf8, title_len);
        NSString* messageStr = mac_nsstring_from_utf8(message_utf8, message_len);
        if ([NSThread isMainThread]) {
            return mac_run_dialog_alert_main(level, buttons, titleStr, messageStr);
        }
        __block int32_t result = JOYEER_UI_ERR_PLATFORM;
        dispatch_sync(dispatch_get_main_queue(), ^{
            result = mac_run_dialog_alert_main(level, buttons, titleStr, messageStr);
        });
        return result;
    }
}

int32_t joyeer_ui_atlas_create(
    int64_t window, uint32_t atlas_id,
    uint32_t width, uint32_t height, uint32_t format) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    os_unfair_lock_unlock(&g_mac_lock);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    return joyeer_ui_internal_atlas_create(atlas_id, width, height, format);
}

int32_t joyeer_ui_atlas_upload(
    int64_t window, uint32_t atlas_id,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    const uint8_t* pixels, int64_t pixels_len) {
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    os_unfair_lock_unlock(&g_mac_lock);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    return joyeer_ui_internal_atlas_upload(atlas_id, x, y, width, height, pixels, pixels_len);
}

int32_t joyeer_ui_frame_submit_batched(
    int64_t window,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count,
    const uint8_t* batches, int64_t batch_count) {
    if (quad_count < 0 || shadow_count < 0 || mono_count < 0 || poly_count < 0 || batch_count < 0) {
        return JOYEER_UI_ERR_INVALID_ARGUMENT;
    }
    if ((quad_count > 0 && !quads) || (shadow_count > 0 && !shadows) ||
        (mono_count > 0 && !mono_sprites) || (poly_count > 0 && !poly_sprites) ||
        (batch_count > 0 && !batches)) {
        return JOYEER_UI_ERR_INVALID_ARGUMENT;
    }
    os_unfair_lock_lock(&g_mac_lock);
    JoyeerUiAppleWindow* win = mac_lookup_locked(window);
    os_unfair_lock_unlock(&g_mac_lock);
    if (!win) return JOYEER_UI_ERR_INVALID_HANDLE;
    return joyeer_ui_internal_metal_submit(
        win, clear_r, clear_g, clear_b, clear_a,
        quads, quad_count, shadows, shadow_count,
        mono_sprites, mono_count, poly_sprites, poly_count,
        batches, batch_count);
}

int32_t joyeer_ui_frame_submit(
    int64_t window,
    float clear_r, float clear_g, float clear_b, float clear_a,
    const uint8_t* quads, int64_t quad_count,
    const uint8_t* shadows, int64_t shadow_count,
    const uint8_t* mono_sprites, int64_t mono_count,
    const uint8_t* poly_sprites, int64_t poly_count) {
    return joyeer_ui_frame_submit_batched(
        window, clear_r, clear_g, clear_b, clear_a,
        quads, quad_count, shadows, shadow_count,
        mono_sprites, mono_count, poly_sprites, poly_count,
        NULL, 0);
}

#endif /* defined(__APPLE__) && !TARGET_OS_IPHONE */
