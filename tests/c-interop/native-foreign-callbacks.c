#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#endif

typedef int16_t (*ScalarCallbackFn)(bool flag, int8_t small, uint16_t u16, float f32, double f64);
typedef uint8_t (*HighBitByteFn)(uint8_t value, bool invert);
typedef int64_t (*StructCallbackFn)(int64_t user_data, int64_t value);
typedef void (*ForeignWorkerFn)(int64_t user_data, int32_t thread_id, int32_t iteration);

int16_t cinterop_call_scalar_cb(
    int64_t fn_addr,
    bool flag,
    int8_t small,
    uint16_t u16,
    float f32,
    double f64) {
    ScalarCallbackFn fn = (ScalarCallbackFn)(uintptr_t)fn_addr;
    return fn(flag, small, u16, f32, f64);
}

uint8_t cinterop_call_highbit_cb(int64_t fn_addr, uint8_t value, bool invert) {
    HighBitByteFn fn = (HighBitByteFn)(uintptr_t)fn_addr;
    return fn(value, invert);
}

int64_t cinterop_call_struct_cb(const uint8_t* record_16b) {
    uint64_t fn_bits = 0;
    int64_t user_data = 0;
    memcpy(&fn_bits, record_16b, 8);
    memcpy(&user_data, record_16b + 8, 8);
    StructCallbackFn fn = (StructCallbackFn)(uintptr_t)fn_bits;
    return fn(user_data, 77);
}

typedef struct WorkerContext {
    ForeignWorkerFn fn;
    int64_t user_data;
    int32_t thread_id;
    int32_t iterations;
    int32_t delay_ms;
} WorkerContext;

#ifdef _WIN32
static DWORD WINAPI worker_main(LPVOID raw) {
    WorkerContext* ctx = (WorkerContext*)raw;
    if (ctx->delay_ms > 0) Sleep((DWORD)ctx->delay_ms);
    for (int32_t i = 0; i < ctx->iterations; ++i) {
        ctx->fn(ctx->user_data, ctx->thread_id, i);
    }
    return 0;
}
#else
static void* worker_main(void* raw) {
    WorkerContext* ctx = (WorkerContext*)raw;
    if (ctx->delay_ms > 0) {
        struct timespec req;
        req.tv_sec = ctx->delay_ms / 1000;
        req.tv_nsec = (long)(ctx->delay_ms % 1000) * 1000000L;
        nanosleep(&req, NULL);
    }
    for (int32_t i = 0; i < ctx->iterations; ++i) {
        ctx->fn(ctx->user_data, ctx->thread_id, i);
    }
    return NULL;
}
#endif

int32_t cinterop_run_on_foreign_threads(
    int64_t fn_addr,
    int64_t user_data,
    int32_t thread_count,
    int32_t iterations) {
    if (thread_count <= 0 || thread_count > 16 || iterations <= 0) return -1;
    ForeignWorkerFn fn = (ForeignWorkerFn)(uintptr_t)fn_addr;
    WorkerContext contexts[16];
#ifdef _WIN32
    HANDLE handles[16];
    for (int32_t t = 0; t < thread_count; ++t) {
        contexts[t].fn = fn;
        contexts[t].user_data = user_data;
        contexts[t].thread_id = t;
        contexts[t].iterations = iterations;
        contexts[t].delay_ms = 0;
        handles[t] = CreateThread(NULL, 0, worker_main, &contexts[t], 0, NULL);
        if (handles[t] == NULL) {
            for (int32_t j = 0; j < t; ++j) {
                WaitForSingleObject(handles[j], INFINITE);
                CloseHandle(handles[j]);
            }
            return -2;
        }
    }
    for (int32_t t = 0; t < thread_count; ++t) {
        WaitForSingleObject(handles[t], INFINITE);
        CloseHandle(handles[t]);
    }
#else
    pthread_t threads[16];
    for (int32_t t = 0; t < thread_count; ++t) {
        contexts[t].fn = fn;
        contexts[t].user_data = user_data;
        contexts[t].thread_id = t;
        contexts[t].iterations = iterations;
        contexts[t].delay_ms = 0;
        if (pthread_create(&threads[t], NULL, worker_main, &contexts[t]) != 0) {
            for (int32_t j = 0; j < t; ++j) pthread_join(threads[j], NULL);
            return -2;
        }
    }
    for (int32_t t = 0; t < thread_count; ++t) {
        pthread_join(threads[t], NULL);
    }
#endif
    return 0;
}

typedef struct AsyncSenderHandle {
    WorkerContext ctx;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} AsyncSenderHandle;

int64_t cinterop_start_delayed_foreign_callback(
    int64_t fn_addr,
    int64_t user_data,
    int32_t delay_ms) {
    AsyncSenderHandle* handle = (AsyncSenderHandle*)calloc(1, sizeof(AsyncSenderHandle));
    if (handle == NULL) return 0;
    handle->ctx.fn = (ForeignWorkerFn)(uintptr_t)fn_addr;
    handle->ctx.user_data = user_data;
    handle->ctx.thread_id = 0;
    handle->ctx.iterations = 1;
    handle->ctx.delay_ms = delay_ms;
#ifdef _WIN32
    handle->thread = CreateThread(NULL, 0, worker_main, &handle->ctx, 0, NULL);
    if (handle->thread == NULL) {
        free(handle);
        return 0;
    }
#else
    if (pthread_create(&handle->thread, NULL, worker_main, &handle->ctx) != 0) {
        free(handle);
        return 0;
    }
#endif
    return (int64_t)(uintptr_t)handle;
}

void cinterop_join_delayed_foreign_callback(int64_t raw_handle) {
    if (raw_handle == 0) return;
    AsyncSenderHandle* handle = (AsyncSenderHandle*)(uintptr_t)raw_handle;
#ifdef _WIN32
    WaitForSingleObject(handle->thread, INFINITE);
    CloseHandle(handle->thread);
#else
    pthread_join(handle->thread, NULL);
#endif
    free(handle);
}
