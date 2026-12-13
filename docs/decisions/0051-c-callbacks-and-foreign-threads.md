# 0051: Asynchronous C callbacks and foreign-thread entry

- Status: proposed (2026-12-11)
- Spec: [§19.11 C callbacks and foreign-thread entry](../../specs/19-c-interop.md#1911-c-callbacks-and-foreign-thread-entry) (provisional)

## Context

Joyeer's restricted C interoperation boundary ([§19](../../specs/19-c-interop.md))
currently admits scalar imports/exports, restricted buffer imports, bare byte
pointers, and runtime-only intrinsics, while explicitly deferring C callbacks
and entry from foreign OS threads (§19.5, §19.6, §19.10).

As a result, native platform HALs that integrate with callback-driven C APIs
(for example, Apple's `VideoToolbox` `VTCompressionSessionCreate` /
`VTDecompressionSessionCreate`, audio/media pipelines, and event-driven OS
services) must write substantial C or Objective-C glue merely to receive an
asynchronous C callback on an OS thread, package payloads, and queue them for
Joyeer polling.

Joyeer's runtime is already thread-safe without a GC or per-thread TLS state
([decision 0017](0017-runtime-thread-safety.md)): the allocator, standard
streams, and panic protocol use OS-assisted sleeping locks and atomic static
slots (`lib/Runtime/core/locks.joyeer`). However, two structural invariants
currently prevent foreign threads from entering Joyeer safely:

1. **Conditional runtime locking is keyed only to `slot 11` (unjoined Joyeer
   threads).** When a program has not called `spawn`, `slot 11` is `0`, so
   `locks.joyeer` skips all locks. A foreign OS thread entering Joyeer would
   race unsynchronized on the allocator and streams. Meanwhile, `entry.joyeer`
   treats a non-zero `slot 11` at `main` exit as an unjoined-thread fatal error.
2. **No compile-time-checked internal C callback adapter exists.** Function
   values (§5.6.1) use the Joyeer calling convention, `@c_export` pollutes the
   global C symbol namespace and requires a unique C identifier, and
   `joyeer_intrinsic_symbol_address` is unchecked string-based link lookup.

Constraints:

- **Zero-cost single-threaded floor ([0017](0017-runtime-thread-safety.md)):**
  single-threaded programs that do not use tasks or foreign callbacks must keep
  the exact one-load, one-branch lock fast path with no extra atomic operations.
- **No public `unsafe`, pointers, or closures:** callbacks stay restricted to
  explicitly authorized native-binding units (§19.1), with no new public
  pointer or C-function-pointer type leaking into ordinary Joyeer APIs.
- **Deterministic destruction and allocation balance:** every foreign callback
  source must be deterministically stopped and drained before `main` returns so
  the allocation-balance check (`slot 0`) runs on a quiescent process.
- **No cross-boundary unwinding:** Joyeer panics retain first-panic-wins
  termination (`slot 38`), and C/C++/ObjC exceptions or `longjmp` may never
  unwind across a callback frame.

## Options considered

1. **Introduce a public C-ABI function type (e.g., `@c_abi (Int, Int): Void`)
   for `@c_extern` parameters.**
   - *Pros:* checks callback parameter signatures directly at each `@c_extern`
     call site.
   - *Cons:* adds a second function-type family to Joyeer's type system,
     complicates generics/protocols/containers, and still fails to handle C APIs
     that pass callbacks inside C structs laid out in `[UInt8]` buffers (such as
     `VTDecompressionOutputCallbackRecord` in `VideoToolbox`), which require the
     callback address as an integer field.
   - *Rejected.*
2. **Reuse `@c_export(symbol: "...")` with `joyeer_intrinsic_symbol_address`.**
   - *Pros:* minimal compiler change.
   - *Cons:* forces every private HAL callback into the global C linker symbol
     table (risking duplicate symbol collisions across modules), and
     `symbol_address` performs no compile-time check that the named symbol even
     exists or is a C-callable adapter.
   - *Rejected.*
3. **Add `@c_callback()` (internal-linkage C-ABI adapter) +
   `joyeer_intrinsic_c_callback_address(function:)` + paired runtime
   foreign-callback registration packed into `slot 11`.**
   - *Pros:* fits the existing `attribute ::= '@' identifier '(' ... ')'`
     grammar with zero parser-grammar changes (empty `()`, matching
     `@compiler_transfer()`); emits an internal-linkage C-ABI adapter reusing
     the backend's existing `emitNativeExport` machinery; checks the target at
     compile time (must be a visible `@c_callback()` top-level function in the
     same authorized module, preserving true internal linkage under both
     whole-program and separate-object compilation); returns `Int` so callbacks
     work both as direct `@c_extern` arguments and inside byte-buffer C structs;
     packs the two 32-bit counters into the single 64-bit `slot 11` (low 32
     bits = unjoined Joyeer threads, high 32 bits = active foreign callback
     sources), keeping `locks.joyeer` and `channels.joyeer` at an unchanged
     single 64-bit `atomicLoad(slot 11) != 0` with zero single-threaded
     regression, zero two-slot tearing, and independent limits (`256` tasks vs.
     `65536` foreign callback sources), while leaving `slot 10` free.
   - *Cons:* does not statically verify that the C callee's prototype matches
     the `@c_callback()` parameter list (same trust boundary as `@c_extern`
     itself without a C header importer).
   - *Chosen.*
4. **Always lock the runtime allocator and streams whenever a program links a
   `@c_callback()` function (compile-time latch instead of runtime counter).**
   - *Pros:* callers cannot forget to acquire/release a runtime scope.
   - *Cons:* cannot detect a forgotten callback-source teardown at process exit
     (so an active foreign thread can still race with `entry.joyeer`'s
     leak-counter check and stdout flush), and pays lock overhead even when a
     linked HAL module's callback path is never activated at runtime.
   - *Rejected* in favor of explicit paired acquire/release wrapped in
     noncopyable `deinit` owners, so leaked/undrained callback sources fail
     deterministically at exit just like unjoined threads.

## Decision

Add provisional authorized C callbacks and foreign-thread entry as
[§19.11](../../specs/19-c-interop.md#1911-c-callbacks-and-foreign-thread-entry):

1. **Declaration (`@c_callback()`):**
   - Authorized native-binding compilation units only (§19.1), including core
     units (§19.4.7).
   - Placed before visibility on a top-level, non-generic free function with a
     required body; takes zero annotation arguments (`@c_callback()`). May be
     combined with `@platform(...)` in either order (§11.5).
   - Mutually exclusive with `@c_extern`, `@c_export`, and `@c_data`; rejected
     on the root executable `main`, methods, initializers, and generic
     functions.
   - Explicit parameter types and explicit result type are required. Only §19.4
     by-value scalar parameters (`borrowing`) and §19.4 scalar or `Void`/`()`
     results are admitted. Buffer adapters (§19.4.3), `pointer:` (§19.4.4),
     `Never` results (C11 `_Noreturn` is not part of a C function-pointer
     type), default parameter values, `@collect` parameters, and `inout`,
     `consuming`, or `initializing` parameters are rejected.
   - Emits a C-ABI adapter with **internal linkage** (no external C symbol).
     The function remains callable as an ordinary Joyeer function within
     authorized units (§19.1; unauthorized direct calls are rejected), is not a
     Joyeer function value (§5.6.1), and is not a `spawn` target (§21.2.1).

2. **Address intrinsic (`joyeer_intrinsic_c_callback_address`):**
   - Compiler-known runtime-only intrinsic (authorized units only, no
     `@c_extern` declaration required, paralleling
     `joyeer_intrinsic_callback_address`; `@c_extern(symbol: "joyeer_intrinsic_c_callback_address")`
     is rejected).
   - Signature shape: `joyeer_intrinsic_c_callback_address(function: name): Int`.
   - `function:` must be a direct named reference (an identifier, optionally
     parenthesized) resolving to a visible `@c_callback()` function declared in
     the **same compilation unit** (same module). Variables, ordinary
     functions, `@c_extern`, `@c_export`, `@c_data`, methods, generic
     functions, and `@c_callback()` functions from another module are rejected.
     Calling it inside a generic function in an authorized unit is valid.
   - Lowers to a verified IR operation returning the integer address of the
     function's internal C-ABI adapter (never the raw Joyeer-ABI body).

3. **Foreign-thread entry and runtime registration:**
   - The runtime exports two C-ABI functions in `joyeer/runtime.h`, compiled in
     a dedicated lazy archive member `lib/Runtime/core/foreign_callbacks.joyeer`
     (`runtime-foreign-callbacks` object, adding zero bytes and zero OS imports
     to single-threaded programs):
     - `int64_t joyeer_runtime_foreign_callback_acquire(void)`
     - `void joyeer_runtime_foreign_callback_release(void)`
     with constants `JOYEER_MAX_FOREIGN_CALLBACKS` (`65536`) and
     `JOYEER_FOREIGN_CALLBACK_LIMIT` (`-1073741824`).
   - **Packed `slot 11` layout:** `slot 11` packs two independent 32-bit
     unsigned counters in one 64-bit atomic word:
     - low 32 bits (`word & 0xFFFFFFFF`): unjoined Joyeer threads (limit 256,
       managed via CAS loops in `threads.joyeer`);
     - high 32 bits (`word >> 32`): active foreign callback sources (limit
       `65536`, managed via CAS loops in `foreign_callbacks.joyeer`).
     `locks.joyeer` (`threadsActive()`) and `channels.joyeer` (deadlock check)
     keep an unchanged single 64-bit `atomicLoad(slot 11) != 0`, preserving
     the single-threaded fast path with zero tearing and leaving `slot 10` free.
   - `acquire` atomically increments the high 32 bits via CAS **before** the
     native API is given the callback address, returning `0` on success or
     `JOYEER_FOREIGN_CALLBACK_LIMIT` if `65536` sources are already active (a
     failed `acquire` does not increment and must not be paired with `release`).
     Purely synchronous callbacks guaranteed to execute only on the calling
     Joyeer thread before the native call returns do not require registration.
   - `release` atomically decrements the high 32 bits via CAS **only after**
     the native API has synchronously stopped and drained every in-flight
     callback; calling `release` when the high 32 bits are `0` panics with
     `foreign callback release underflow` without disturbing live Joyeer
     threads in the low 32 bits.
   - No `public` registration guard is added to the ordinary prelude or
     `System` (preserving §19.1 authorization isolation); §19.11.3 documents
     the canonical noncopyable `deinit` field-guard pattern relying on §4.7
     destruction order (`deinit` runs before fields are destroyed).
   - A foreign OS thread (not an async POSIX signal handler) entered through a
     `@c_callback()` while at least one foreign-callback source is acquired may
     execute ordinary Joyeer code, allocate and free managed values, use
     `print`, synchronize through thread-safe primitives/channels (concurrent
     re-entry on multiple foreign threads is supported by the runtime;
     synchronizing shared `userData` is the binding author's duty), and `panic`
     (via `slot 38` first-panic-wins termination without unwinding across C
     frames).
   - `entry.joyeer` reads `slot 11` once after `joyeer_main` returns and
     reports distinct deterministic errors if `high != 0`
     (`Joyeer runtime error: N foreign callback source(s) not released`) or
     `low != 0` (`Joyeer runtime error: N thread(s) not joined`).

4. **Process-launch restriction:**
   - Any program (root module and all source dependencies, regardless of
     reachability or generic instantiation) that uses
     `joyeer_intrinsic_c_callback_address` or declares/calls a
     `@c_extern(symbol: "joyeer_runtime_foreign_callback_acquire")` binding may
     not call or take a function value of `System.runProcess` or
     `System.startProcess`
     (`semantic-analysis.run-process-with-foreign-callbacks`; if `spawn` is
     also present, `semantic-analysis.run-process-with-tasks` is emitted once
     per use), enforcing the same multi-threaded `fork` safety rule as `spawn`
     (§21.6).

5. **Memory and ownership boundary:**
   - Extends [decision 0038](0038-scoped-native-memory.md)'s "Callbacks and
     cross-thread access" boundary with an authorized-only exception without
     relaxing managed-buffer retention, and leaves the zero-callback UI HAL
     architecture of [0043](0043-ui-platform-hal-and-scene-abi.md) and
     [0049](0049-mobile-ui-hal-and-host-driven-appdriver.md) unchanged. Scoped
     native memory rules (§19.10) remain unchanged: managed `pointer:` and
     borrowed buffers must never be retained for asynchronous callback use.
     Callback context crosses via scalar `userData` (`Int`) holding an opaque
     generational handle or separately owned native record whose lifetime is
     governed by a noncopyable `deinit` owner that stops, drains, and calls
     `release`.

## Consequences

- **Easier:** authorized HAL modules can write C callback bodies (such as
  `VideoToolbox` encode/decode output handlers, audio callbacks, or OS
  completion callbacks) directly in Joyeer with deterministic `deinit`
  teardown, shrinking native C/ObjC shims.
- **Unchanged:** single-threaded runtime performance and `hello` binary size
  (dedicated lazy archive member, unchanged single-load lock fast path);
  ordinary Joyeer code remains free of raw pointers, C function types, and
  public `unsafe`.
- **Harder / responsibility:** binding authors remain responsible for matching
  the target C callback prototype, synchronizing shared `userData` across
  concurrent callback invocations, ensuring no C++/ObjC exception or `longjmp`
  crosses the callback frame, and synchronously draining foreign callbacks
  before `release` in `deinit`.
- **Required diagnostics:**
  - `type-checking.invalid-annotation` for arguments on `@c_callback()` or
    combining `@c_callback()` with another C annotation (and
    `platform.invalid-annotation` on unselected `@platform` variants).
  - `type-checking.unauthorized-native-binding` /
    `type-checking.unauthorized-intrinsic` outside `--runtime-module`
    (including unauthorized direct calls to a `@c_callback()` function).
  - `type-checking.invalid-native-declaration` for bodyless `@c_callback()`,
    missing return type, or `@c_callback()` on root `main`.
  - `type-checking.generic-native-binding` for generic `@c_callback()`.
  - `type-checking.unsupported-native-signature` for buffer parameters,
    `pointer:`, `Never` results, or non-`borrowing` parameters.
  - `type-checking.invalid-default-parameter` /
    `type-checking.invalid-collect-parameter` for default values or `@collect`
    on `@c_callback()` parameters.
  - `type-checking.not-a-function-value` / `type-checking.spawn-target-unsupported`
    when using a `@c_callback()` function as a function value or `spawn` target.
  - `type-checking.invalid-c-callback-target` when
    `joyeer_intrinsic_c_callback_address` targets anything other than a visible
    same-module `@c_callback()` top-level function.
  - `semantic-analysis.run-process-with-foreign-callbacks` when combined with
    `System.runProcess` / `System.startProcess`.
  - IR verifier checks rejecting `cCallback` on external functions, non-runtime
    contexts, non-empty symbols, invalid signatures, or taking a callback
    adapter address of a non-`cCallback` function.

## Evidence

- `example/remote-desktop/hal/native/rd_host_macos.m` and
  `rd_decoder_macos.m` demonstrate the concrete callback pattern
  (`rd_vt_output_callback` and `rd_dec_output_cb` invoked from `VideoToolbox`
  worker threads, with `VTDecompressionOutputCallbackRecord` requiring the
  callback pointer inside a C struct and deterministic drain in `destroy`).
- `lib/Runtime/core/locks.joyeer`, `lib/Runtime/core/threads.joyeer`,
  `lib/Runtime/core/channels.joyeer`, `lib/Runtime/core/entry.joyeer`, and
  [decision 0017](0017-runtime-thread-safety.md) confirm that the runtime's
  locks, channel deadlock check, and panic protocol have no per-thread TLS
  dependency and already gate on `slot 11 != 0`.
- `compiler/backend/native_functions.cpp` (`emitNativeExport`, invoked from
  `compiler/backend/native_types.cpp`) already emits C-ABI wrappers around
  Joyeer functions with target narrow-integer attributes, `nounwind`, and
  `UWTableKind::Async`.
