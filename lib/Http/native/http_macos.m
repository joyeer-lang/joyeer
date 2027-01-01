#ifdef __APPLE__

@import Foundation;

#include "http_native.h"

#include <os/lock.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define JOYEER_HTTP_MAX_HANDLES 1024u

typedef enum JoyeerHttpObjKind {
    JOYEER_HTTP_OBJ_STREAM = 1,
    JOYEER_HTTP_OBJ_WS = 2,
} JoyeerHttpObjKind;

typedef struct JoyeerHttpObj {
    _Atomic int32_t refcount;
    JoyeerHttpObjKind kind;
    NSCondition* cond;
    NSURLSession* session;
    NSURLSessionTask* task;

    // HTTP stream state
    BOOL response_ready;
    NSInteger status_code;
    NSMutableData* buffer;

    // WebSocket state
    BOOL ws_opened;
    BOOL ws_peer_closed;
    NSInteger ws_reject_status;

    // Shared lifecycle state
    BOOL finished;
    BOOL closed;
    NSError* error;
} JoyeerHttpObj;

typedef struct JoyeerHttpSlot {
    uint32_t generation;
    bool occupied;
    JoyeerHttpObj* obj;
} JoyeerHttpSlot;

static os_unfair_lock g_http_lock = OS_UNFAIR_LOCK_INIT;
static JoyeerHttpSlot g_http_slots[JOYEER_HTTP_MAX_HANDLES];

static void http_write_u32_le(uint8_t* dst, uint32_t v) {
    if (!dst) return;
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void http_write_error_cstr(
    const char* msg, uint8_t* out_err, int32_t out_err_cap, uint8_t* out_err_len_4b) {
    if (!msg) msg = "unknown HTTP error";
    size_t len = strlen(msg);
    if (out_err_cap <= 0 || !out_err) {
        http_write_u32_le(out_err_len_4b, 0);
        return;
    }
    if (len > (size_t)out_err_cap) len = (size_t)out_err_cap;
    memcpy(out_err, msg, len);
    http_write_u32_le(out_err_len_4b, (uint32_t)len);
}

static void http_write_error_nsstring(
    NSString* msg, uint8_t* out_err, int32_t out_err_cap, uint8_t* out_err_len_4b) {
    if (!msg || msg.length == 0) {
        http_write_error_cstr("HTTP request failed", out_err, out_err_cap, out_err_len_4b);
        return;
    }
    NSData* utf8 = [msg dataUsingEncoding:NSUTF8StringEncoding];
    if (!utf8 || utf8.length == 0 || !out_err || out_err_cap <= 0) {
        http_write_u32_le(out_err_len_4b, 0);
        return;
    }
    size_t len = (size_t)utf8.length;
    if (len > (size_t)out_err_cap) len = (size_t)out_err_cap;
    memcpy(out_err, utf8.bytes, len);
    http_write_u32_le(out_err_len_4b, (uint32_t)len);
}

static void http_obj_retain(JoyeerHttpObj* obj) {
    if (obj) {
        atomic_fetch_add_explicit(&obj->refcount, 1, memory_order_relaxed);
    }
}

static void http_obj_release(JoyeerHttpObj* obj) {
    if (!obj) return;
    if (atomic_fetch_sub_explicit(&obj->refcount, 1, memory_order_acq_rel) == 1) {
        @autoreleasepool {
            [obj->error release];
            [obj->buffer release];
            [obj->task release];
            [obj->session release];
            [obj->cond release];
        }
        free(obj);
    }
}

static int64_t http_encode_handle(uint32_t slot, uint32_t generation) {
    return ((int64_t)generation << 16) | (int64_t)(slot + 1u);
}

static bool http_decode_handle(int64_t handle, uint32_t* out_slot, uint32_t* out_gen) {
    if (handle <= 0) return false;
    uint32_t slot_plus_one = (uint32_t)(handle & 0xFFFF);
    uint32_t gen = (uint32_t)(((uint64_t)handle >> 16) & 0xFFFFFFFFu);
    if (slot_plus_one == 0 || slot_plus_one > JOYEER_HTTP_MAX_HANDLES || gen == 0) return false;
    *out_slot = slot_plus_one - 1u;
    *out_gen = gen;
    return true;
}

static int64_t http_register_obj(JoyeerHttpObj* obj) {
    os_unfair_lock_lock(&g_http_lock);
    for (uint32_t i = 0; i < JOYEER_HTTP_MAX_HANDLES; ++i) {
        if (!g_http_slots[i].occupied) {
            uint32_t gen = g_http_slots[i].generation + 1u;
            if (gen == 0) gen = 1u;
            g_http_slots[i].generation = gen;
            g_http_slots[i].occupied = true;
            g_http_slots[i].obj = obj;
            os_unfair_lock_unlock(&g_http_lock);
            return http_encode_handle(i, gen);
        }
    }
    os_unfair_lock_unlock(&g_http_lock);
    return 0;
}

static JoyeerHttpObj* http_lookup_and_retain(int64_t handle, JoyeerHttpObjKind expected_kind) {
    uint32_t slot = 0, gen = 0;
    if (!http_decode_handle(handle, &slot, &gen)) return NULL;
    os_unfair_lock_lock(&g_http_lock);
    JoyeerHttpObj* obj = NULL;
    if (g_http_slots[slot].occupied && g_http_slots[slot].generation == gen) {
        JoyeerHttpObj* candidate = g_http_slots[slot].obj;
        if (candidate && candidate->kind == expected_kind) {
            http_obj_retain(candidate);
            obj = candidate;
        }
    }
    os_unfair_lock_unlock(&g_http_lock);
    return obj;
}

static JoyeerHttpObj* http_take_slot(int64_t handle) {
    uint32_t slot = 0, gen = 0;
    if (!http_decode_handle(handle, &slot, &gen)) return NULL;
    os_unfair_lock_lock(&g_http_lock);
    JoyeerHttpObj* obj = NULL;
    if (g_http_slots[slot].occupied && g_http_slots[slot].generation == gen) {
        obj = g_http_slots[slot].obj;
        g_http_slots[slot].occupied = false;
        g_http_slots[slot].obj = NULL;
    }
    os_unfair_lock_unlock(&g_http_lock);
    return obj;
}

static NSString* http_nsstring(const uint8_t* bytes, int64_t len) {
    if (!bytes || len <= 0) return @"";
    NSString* s = [[[NSString alloc] initWithBytes:bytes
                                            length:(NSUInteger)len
                                          encoding:NSUTF8StringEncoding] autorelease];
    return s ? s : @"";
}

static NSURL* http_build_url(
    NSString* scheme, NSString* host, int32_t port, NSString* path) {
    NSString* hostPart = host;
    if ([host containsString:@":"] && ![host hasPrefix:@"["]) {
        hostPart = [NSString stringWithFormat:@"[%@]", host];
    }
    BOOL isDefaultPort =
        (([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"ws"]) && port == 80) ||
        (([scheme isEqualToString:@"https"] || [scheme isEqualToString:@"wss"]) && port == 443);
    NSString* portPart = isDefaultPort ? @"" : [NSString stringWithFormat:@":%d", port];
    NSString* pathPart = [path hasPrefix:@"/"] ? path : [@"/" stringByAppendingString:path];
    NSString* full = [NSString stringWithFormat:@"%@://%@%@%@", scheme, hostPart, portPart, pathPart];
    return [NSURL URLWithString:full];
}

static void http_apply_headers(NSMutableURLRequest* req, NSString* headers, NSString* userAgent) {
    NSString* ua = (userAgent && userAgent.length > 0) ? userAgent : @"JoyeerHttp/1.0";
    [req setValue:ua forHTTPHeaderField:@"User-Agent"];
    if (!headers || headers.length == 0) return;

    NSCharacterSet* ws = [NSCharacterSet whitespaceAndNewlineCharacterSet];
    NSArray<NSString*>* lines = [headers componentsSeparatedByString:@"\n"];
    for (NSString* rawLine in lines) {
        NSString* line = [rawLine stringByTrimmingCharactersInSet:ws];
        if (line.length == 0) continue;
        NSRange colon = [line rangeOfString:@":"];
        if (colon.location == NSNotFound || colon.location == 0) continue;
        NSString* key = [[line substringToIndex:colon.location] stringByTrimmingCharactersInSet:ws];
        NSString* val = [[line substringFromIndex:(colon.location + 1)] stringByTrimmingCharactersInSet:ws];
        if (key.length > 0) {
            [req setValue:val forHTTPHeaderField:key];
        }
    }
}

@interface JoyeerHttpStreamDelegate : NSObject <NSURLSessionDataDelegate> {
@public
    JoyeerHttpObj* _obj;
}
- (instancetype)initWithObj:(JoyeerHttpObj*)obj;
@end

@implementation JoyeerHttpStreamDelegate

- (instancetype)initWithObj:(JoyeerHttpObj*)obj {
    self = [super init];
    if (self) {
        http_obj_retain(obj);
        _obj = obj;
    }
    return self;
}

- (void)dealloc {
    http_obj_release(_obj);
    _obj = NULL;
    [super dealloc];
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
didReceiveResponse:(NSURLResponse*)response
 completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    (void)session;
    (void)dataTask;
    [_obj->cond lock];
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        _obj->status_code = ((NSHTTPURLResponse*)response).statusCode;
    } else {
        _obj->status_code = 200;
    }
    _obj->response_ready = YES;
    [_obj->cond broadcast];
    BOOL closed = _obj->closed;
    [_obj->cond unlock];
    completionHandler(closed ? NSURLSessionResponseCancel : NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session
          dataTask:(NSURLSessionDataTask*)dataTask
    didReceiveData:(NSData*)data {
    (void)session;
    (void)dataTask;
    if (!data || data.length == 0) return;
    [_obj->cond lock];
    if (!_obj->closed) {
        [_obj->buffer appendData:data];
        [_obj->cond broadcast];
    }
    [_obj->cond unlock];
}

- (void)URLSession:(NSURLSession*)session
              task:(NSURLSessionTask*)task
didCompleteWithError:(NSError*)error {
    (void)session;
    (void)task;
    [_obj->cond lock];
    if (error && !_obj->closed && !_obj->error) {
        _obj->error = [error retain];
    }
    _obj->finished = YES;
    _obj->response_ready = YES;
    [_obj->cond broadcast];
    [_obj->cond unlock];
}

@end

@interface JoyeerWsDelegate : NSObject <NSURLSessionWebSocketDelegate> {
@public
    JoyeerHttpObj* _obj;
}
- (instancetype)initWithObj:(JoyeerHttpObj*)obj;
@end

@implementation JoyeerWsDelegate

- (instancetype)initWithObj:(JoyeerHttpObj*)obj {
    self = [super init];
    if (self) {
        http_obj_retain(obj);
        _obj = obj;
    }
    return self;
}

- (void)dealloc {
    http_obj_release(_obj);
    _obj = NULL;
    [super dealloc];
}

- (void)URLSession:(NSURLSession*)session
     webSocketTask:(NSURLSessionWebSocketTask*)webSocketTask
didOpenWithProtocol:(NSString*)protocol {
    (void)session;
    (void)webSocketTask;
    (void)protocol;
    [_obj->cond lock];
    _obj->ws_opened = YES;
    [_obj->cond broadcast];
    [_obj->cond unlock];
}

- (void)URLSession:(NSURLSession*)session
     webSocketTask:(NSURLSessionWebSocketTask*)webSocketTask
  didCloseWithCode:(NSURLSessionWebSocketCloseCode)closeCode
            reason:(NSData*)reason {
    (void)session;
    (void)webSocketTask;
    (void)closeCode;
    (void)reason;
    [_obj->cond lock];
    _obj->ws_peer_closed = YES;
    [_obj->cond broadcast];
    [_obj->cond unlock];
}

- (void)URLSession:(NSURLSession*)session
              task:(NSURLSessionTask*)task
didCompleteWithError:(NSError*)error {
    (void)session;
    [_obj->cond lock];
    if ([task.response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSInteger code = ((NSHTTPURLResponse*)task.response).statusCode;
        if (code > 0 && code != 101) {
            _obj->ws_reject_status = code;
        }
    }
    if (error && !_obj->closed && !_obj->error) {
        _obj->error = [error retain];
    }
    _obj->finished = YES;
    [_obj->cond broadcast];
    [_obj->cond unlock];
}

@end

void joyeer_http_close(int64_t handle) {
    if (handle == 0) return;
    JoyeerHttpObj* obj = http_take_slot(handle);
    if (!obj) return;
    @autoreleasepool {
        [obj->cond lock];
        obj->closed = YES;
        [obj->cond broadcast];
        [obj->cond unlock];

        [obj->task cancel];
        [obj->session invalidateAndCancel];
    }
    http_obj_release(obj);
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
    http_write_u32_le(out_status_4b, 0);
    http_write_u32_le(out_err_len_4b, 0);

    @autoreleasepool {
        NSString* methodStr = http_nsstring(method_utf8, method_len);
        NSString* hostStr = http_nsstring(host_utf8, host_len);
        NSString* pathStr = http_nsstring(path_utf8, path_len);
        NSString* headersStr = http_nsstring(headers_utf8, headers_len);
        NSString* uaStr = http_nsstring(user_agent_utf8, user_agent_len);

        NSURL* url = http_build_url(use_tls ? @"https" : @"http", hostStr, port, pathStr);
        if (!url) {
            http_write_error_cstr("invalid HTTP URL", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }

        double timeoutSec = (timeout_ms > 0) ? ((double)timeout_ms / 1000.0) : 30.0;
        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:timeoutSec];
        [req setHTTPMethod:methodStr];
        http_apply_headers(req, headersStr, uaStr);
        if (body_len > 0 && body_bytes) {
            [req setHTTPBody:[NSData dataWithBytes:body_bytes length:(NSUInteger)body_len]];
        }

        JoyeerHttpObj* obj = (JoyeerHttpObj*)calloc(1, sizeof(JoyeerHttpObj));
        if (!obj) {
            http_write_error_cstr("out of memory", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        atomic_init(&obj->refcount, 1);
        obj->kind = JOYEER_HTTP_OBJ_STREAM;
        obj->cond = [[NSCondition alloc] init];
        obj->buffer = [[NSMutableData alloc] init];

        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        cfg.timeoutIntervalForRequest = timeoutSec;
        cfg.timeoutIntervalForResource = (timeoutSec > 300.0) ? timeoutSec : 300.0;

        NSOperationQueue* queue = [[[NSOperationQueue alloc] init] autorelease];
        queue.maxConcurrentOperationCount = 1;

        JoyeerHttpStreamDelegate* delegate = [[[JoyeerHttpStreamDelegate alloc] initWithObj:obj] autorelease];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg delegate:delegate delegateQueue:queue];
        NSURLSessionDataTask* task = [session dataTaskWithRequest:req];
        obj->session = [session retain];
        obj->task = [task retain];

        [task resume];

        NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:(timeoutSec + 2.0)];
        [obj->cond lock];
        while (!obj->response_ready && !obj->finished && !obj->closed) {
            if (![obj->cond waitUntilDate:deadline]) {
                break;
            }
        }
        BOOL ready = obj->response_ready;
        NSInteger status = obj->status_code;
        NSError* err = obj->error ? [obj->error retain] : nil;
        [obj->cond unlock];

        if (!ready) {
            [obj->task cancel];
            [obj->session invalidateAndCancel];
            http_obj_release(obj);
            [err release];
            http_write_error_cstr("HTTP request timed out waiting for response headers", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }

        if (status == 0 && err) {
            NSString* desc = [err localizedDescription];
            http_write_error_nsstring(desc, out_err, out_err_cap, out_err_len_4b);
            [err release];
            [obj->task cancel];
            [obj->session invalidateAndCancel];
            http_obj_release(obj);
            return 0;
        }
        [err release];

        int64_t handle = http_register_obj(obj);
        if (handle == 0) {
            [obj->task cancel];
            [obj->session invalidateAndCancel];
            http_obj_release(obj);
            http_write_error_cstr("HTTP handle table exhausted", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        http_write_u32_le(out_status_4b, (uint32_t)status);
        return handle;
    }
}

int32_t joyeer_http_read(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    http_write_u32_le(out_err_len_4b, 0);
    if (!out_buf || max_bytes <= 0) {
        http_write_error_cstr("invalid HTTP read buffer", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    JoyeerHttpObj* obj = http_lookup_and_retain(handle, JOYEER_HTTP_OBJ_STREAM);
    if (!obj) {
        http_write_error_cstr("invalid HTTP stream handle", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    int32_t result = 0;
    @autoreleasepool {
        [obj->cond lock];
        while (obj->buffer.length == 0 && !obj->finished && !obj->closed) {
            [obj->cond wait];
        }
        if (obj->buffer.length > 0) {
            size_t avail = (size_t)obj->buffer.length;
            size_t take = (avail > (size_t)max_bytes) ? (size_t)max_bytes : avail;
            memcpy(out_buf, obj->buffer.bytes, take);
            [obj->buffer replaceBytesInRange:NSMakeRange(0, take) withBytes:NULL length:0];
            result = (int32_t)take;
        } else if (obj->error && !obj->closed) {
            http_write_error_nsstring([obj->error localizedDescription], out_err, out_err_cap, out_err_len_4b);
            result = -1;
        } else {
            result = 0;
        }
        [obj->cond unlock];
    }
    http_obj_release(obj);
    return result;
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
    http_write_u32_le(out_err_len_4b, 0);

    @autoreleasepool {
        NSString* hostStr = http_nsstring(host_utf8, host_len);
        NSString* pathStr = http_nsstring(path_utf8, path_len);
        NSString* headersStr = http_nsstring(headers_utf8, headers_len);
        NSString* uaStr = http_nsstring(user_agent_utf8, user_agent_len);

        NSURL* url = http_build_url(use_tls ? @"wss" : @"ws", hostStr, port, pathStr);
        if (!url) {
            http_write_error_cstr("invalid WebSocket URL", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }

        double timeoutSec = (timeout_ms > 0) ? ((double)timeout_ms / 1000.0) : 30.0;
        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:timeoutSec];
        http_apply_headers(req, headersStr, uaStr);

        JoyeerHttpObj* obj = (JoyeerHttpObj*)calloc(1, sizeof(JoyeerHttpObj));
        if (!obj) {
            http_write_error_cstr("out of memory", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        atomic_init(&obj->refcount, 1);
        obj->kind = JOYEER_HTTP_OBJ_WS;
        obj->cond = [[NSCondition alloc] init];

        NSURLSessionConfiguration* cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        cfg.timeoutIntervalForRequest = timeoutSec;

        NSOperationQueue* queue = [[[NSOperationQueue alloc] init] autorelease];
        queue.maxConcurrentOperationCount = 1;

        JoyeerWsDelegate* delegate = [[[JoyeerWsDelegate alloc] initWithObj:obj] autorelease];
        NSURLSession* session = [NSURLSession sessionWithConfiguration:cfg delegate:delegate delegateQueue:queue];
        NSURLSessionWebSocketTask* wsTask = [session webSocketTaskWithRequest:req];
        wsTask.maximumMessageSize = 16 * 1024 * 1024;
        obj->session = [session retain];
        obj->task = [wsTask retain];

        [wsTask resume];

        NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:(timeoutSec + 2.0)];
        [obj->cond lock];
        while (!obj->ws_opened && !obj->finished && !obj->closed) {
            if (![obj->cond waitUntilDate:deadline]) {
                break;
            }
        }
        BOOL opened = obj->ws_opened;
        NSInteger rejectStatus = obj->ws_reject_status;
        NSError* err = obj->error ? [obj->error retain] : nil;
        [obj->cond unlock];

        if (!opened) {
            if (rejectStatus > 0) {
                NSString* msg = [NSString stringWithFormat:@"WebSocket upgrade rejected (HTTP %ld)", (long)rejectStatus];
                http_write_error_nsstring(msg, out_err, out_err_cap, out_err_len_4b);
            } else if (err) {
                http_write_error_nsstring([err localizedDescription], out_err, out_err_cap, out_err_len_4b);
            } else {
                http_write_error_cstr("WebSocket handshake timed out", out_err, out_err_cap, out_err_len_4b);
            }
            [err release];
            [obj->task cancel];
            [obj->session invalidateAndCancel];
            http_obj_release(obj);
            return 0;
        }
        [err release];

        int64_t handle = http_register_obj(obj);
        if (handle == 0) {
            [obj->task cancel];
            [obj->session invalidateAndCancel];
            http_obj_release(obj);
            http_write_error_cstr("WebSocket handle table exhausted", out_err, out_err_cap, out_err_len_4b);
            return 0;
        }
        return handle;
    }
}

int32_t joyeer_ws_send(
    int64_t handle,
    int32_t is_binary,
    const uint8_t* data, int64_t data_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    http_write_u32_le(out_err_len_4b, 0);
    if (data_len < 0 || (data_len > 0 && !data)) {
        http_write_error_cstr("invalid WebSocket send buffer", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    JoyeerHttpObj* obj = http_lookup_and_retain(handle, JOYEER_HTTP_OBJ_WS);
    if (!obj) {
        http_write_error_cstr("WebSocket is closed", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    int32_t result = 0;
    @autoreleasepool {
        NSURLSessionWebSocketMessage* msg = nil;
        if (is_binary) {
            NSData* payload = (data_len > 0)
                ? [NSData dataWithBytes:data length:(NSUInteger)data_len]
                : [NSData data];
            msg = [[[NSURLSessionWebSocketMessage alloc] initWithData:payload] autorelease];
        } else {
            NSString* text = (data_len > 0)
                ? [[[NSString alloc] initWithBytes:data length:(NSUInteger)data_len encoding:NSUTF8StringEncoding] autorelease]
                : @"";
            if (!text) {
                http_write_error_cstr("WebSocket text payload is not valid UTF-8", out_err, out_err_cap, out_err_len_4b);
                http_obj_release(obj);
                return -1;
            }
            msg = [[[NSURLSessionWebSocketMessage alloc] initWithString:text] autorelease];
        }

        NSCondition* waitCond = [[NSCondition alloc] init];
        __block BOOL done = NO;
        __block NSError* sendErr = nil;

        NSURLSessionWebSocketTask* wsTask = (NSURLSessionWebSocketTask*)obj->task;
        [wsTask sendMessage:msg completionHandler:^(NSError* error) {
            [waitCond lock];
            if (error) sendErr = [error retain];
            done = YES;
            [waitCond signal];
            [waitCond unlock];
        }];

        [waitCond lock];
        while (!done) {
            [waitCond wait];
        }
        [waitCond unlock];
        [waitCond release];

        if (sendErr) {
            http_write_error_nsstring([sendErr localizedDescription], out_err, out_err_cap, out_err_len_4b);
            [sendErr release];
            result = -1;
        }
    }
    http_obj_release(obj);
    return result;
}

int32_t joyeer_ws_recv(
    int64_t handle,
    uint8_t* out_buf, int32_t max_bytes,
    uint8_t* out_kind_4b,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    http_write_u32_le(out_kind_4b, JOYEER_WS_KIND_CLOSED);
    http_write_u32_le(out_err_len_4b, 0);
    if (!out_buf || max_bytes <= 0) {
        http_write_error_cstr("invalid WebSocket receive buffer", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    JoyeerHttpObj* obj = http_lookup_and_retain(handle, JOYEER_HTTP_OBJ_WS);
    if (!obj) {
        http_write_error_cstr("WebSocket is closed", out_err, out_err_cap, out_err_len_4b);
        return -1;
    }

    int32_t result = 0;
    @autoreleasepool {
        NSCondition* waitCond = [[NSCondition alloc] init];
        __block BOOL done = NO;
        __block NSURLSessionWebSocketMessage* received = nil;
        __block NSError* recvErr = nil;

        NSURLSessionWebSocketTask* wsTask = (NSURLSessionWebSocketTask*)obj->task;
        [wsTask receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage* message, NSError* error) {
            [waitCond lock];
            if (message) received = [message retain];
            if (error) recvErr = [error retain];
            done = YES;
            [waitCond signal];
            [waitCond unlock];
        }];

        [waitCond lock];
        while (!done) {
            [waitCond wait];
        }
        [waitCond unlock];
        [waitCond release];

        if (received) {
            NSData* payload = nil;
            if (received.type == NSURLSessionWebSocketMessageTypeString) {
                http_write_u32_le(out_kind_4b, JOYEER_WS_KIND_TEXT);
                NSString* s = received.string ? received.string : @"";
                payload = [s dataUsingEncoding:NSUTF8StringEncoding];
            } else {
                http_write_u32_le(out_kind_4b, JOYEER_WS_KIND_BINARY);
                payload = received.data ? received.data : [NSData data];
            }
            size_t len = payload ? (size_t)payload.length : 0u;
            if (len > (size_t)max_bytes) {
                http_write_error_cstr("WebSocket message exceeds maxBytes", out_err, out_err_cap, out_err_len_4b);
                result = -1;
            } else {
                if (len > 0) {
                    memcpy(out_buf, payload.bytes, len);
                }
                result = (int32_t)len;
            }
            [received release];
            [recvErr release];
        } else {
            [obj->cond lock];
            BOOL isClosed = obj->ws_peer_closed || obj->closed ||
                wsTask.closeCode != NSURLSessionWebSocketCloseCodeInvalid;
            [obj->cond unlock];
            if (isClosed || !recvErr) {
                http_write_u32_le(out_kind_4b, JOYEER_WS_KIND_CLOSED);
                result = 0;
            } else {
                http_write_error_nsstring([recvErr localizedDescription], out_err, out_err_cap, out_err_len_4b);
                result = -1;
            }
            [recvErr release];
        }
    }
    http_obj_release(obj);
    return result;
}

int32_t joyeer_ws_shutdown(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    http_write_u32_le(out_err_len_4b, 0);
    JoyeerHttpObj* obj = http_lookup_and_retain(handle, JOYEER_HTTP_OBJ_WS);
    if (!obj) return 0;

    @autoreleasepool {
        NSData* reasonData = (reason_len > 0 && reason_utf8)
            ? [NSData dataWithBytes:reason_utf8 length:(NSUInteger)reason_len]
            : nil;
        NSURLSessionWebSocketTask* wsTask = (NSURLSessionWebSocketTask*)obj->task;
        [wsTask cancelWithCloseCode:(NSURLSessionWebSocketCloseCode)status reason:reasonData];
    }
    http_obj_release(obj);
    return 0;
}

int32_t joyeer_ws_close(
    int64_t handle,
    uint16_t status,
    const uint8_t* reason_utf8, int64_t reason_len,
    uint8_t* out_err, int32_t out_err_cap,
    uint8_t* out_err_len_4b) {
    http_write_u32_le(out_err_len_4b, 0);
    JoyeerHttpObj* obj = http_lookup_and_retain(handle, JOYEER_HTTP_OBJ_WS);
    if (!obj) return 0;

    @autoreleasepool {
        NSData* reasonData = (reason_len > 0 && reason_utf8)
            ? [NSData dataWithBytes:reason_utf8 length:(NSUInteger)reason_len]
            : nil;
        NSURLSessionWebSocketTask* wsTask = (NSURLSessionWebSocketTask*)obj->task;
        [wsTask cancelWithCloseCode:(NSURLSessionWebSocketCloseCode)status reason:reasonData];

        // Give the RFC 6455 close handshake a short window to flush before forceClose tears down the session.
        NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:1.5];
        [obj->cond lock];
        while (!obj->ws_peer_closed && !obj->finished && !obj->closed) {
            if (![obj->cond waitUntilDate:deadline]) {
                break;
            }
        }
        [obj->cond unlock];
    }
    http_obj_release(obj);
    return 0;
}

#endif /* __APPLE__ */
