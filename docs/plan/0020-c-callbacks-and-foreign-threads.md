# 0020: Asynchronous C callbacks and foreign-thread entry

- Status: in progress (updated 2026-12-11)
- Decisions: [0051](../decisions/0051-c-callbacks-and-foreign-threads.md)
  (proposed); builds on [0015](../decisions/0015-noncopyable-and-linear-types.md),
  [0016](../decisions/0016-thread-primitives.md),
  [0017](../decisions/0017-runtime-thread-safety.md),
  [0020](../decisions/0020-function-values.md), and
  [0038](../decisions/0038-scoped-native-memory.md)
- Spec: [§19 C Interoperation](../../specs/19-c-interop.md) (§19.2, §19.4.5,
  §19.4.7, §19.5, §19.6, §19.10, §19.11),
  [§5.6.1](../../specs/05-expressions.md#561-function-values),
  [§11.4–11.5](../../specs/11-annotations.md#114-c-binding-annotations),
  [§20.4 / §20.7](../../specs/20-protocols.md),
  [§21.2.1 / §21.9](../../specs/21-concurrency.md),
  [Appendix C](../../specs/appendix-c-grammar.md)

## Goal

Enable explicitly authorized native-binding compilation units (`--runtime-module`
/ `native-bindings = true`) to define internal-linkage C-ABI callbacks with
`@c_callback()`, obtain their verified C function-pointer address via
`joyeer_intrinsic_c_callback_address(function:)`, and safely re-enter Joyeer
from foreign OS threads (such as `VideoToolbox`, GCD, Win32 threadpools, or
C-library worker threads) under an explicit, deterministic runtime registration
protocol that preserves single-threaded zero-cost locking and process-exit
allocation-balance verification.

## Definition of done

- `specs/19-c-interop.md` (§19.11 and cross-references), `specs/11-annotations.md`,
  `specs/appendix-c-grammar.md`, and `docs/decisions/0051-c-callbacks-and-foreign-threads.md`
  have been reviewed by `language-designer` with all design blockers resolved.
- Runtime (`lib/Runtime/core/foreign_callbacks.joyeer`, `threads.joyeer`,
  `entry.joyeer`, `lib/Runtime/include/joyeer/runtime.h`) exports
  `joyeer_runtime_foreign_callback_acquire` and
  `joyeer_runtime_foreign_callback_release` in a dedicated lazy archive member,
  packs unjoined Joyeer threads (low 32 bits, limit 256) and active foreign
  callback sources (high 32 bits, limit `65536`) into `slot 11` via CAS loops,
  preserves the single-threaded one-load/one-branch fast path in `locks.joyeer`
  and `channels.joyeer`, and reports unreleased foreign callback sources
  separately from unjoined threads in `entry.joyeer`.
- Compiler frontend, IR, IR verifier (in both `JoyeerCompilerCore` and
  `JoyeerBackend`), and LLVM backend support `@c_callback()` and
  `joyeer_intrinsic_c_callback_address(function:)`, enforce authorization,
  signature rules, internal linkage, debug scopes, and the `System.runProcess` /
  `System.startProcess` restriction.
- Focused unit tests (`tests/unittests/compiler/cinterop_test.cpp`,
  `tests/unittests/runtime/`), durable C-interop fixtures (`tests/c-interop/`),
  and real multi-threaded foreign-thread E2E tests (including allocation,
  `print`, cross-thread channel/buffer handoff, panic-from-foreign-thread death
  test, and unreleased-source exit error test) pass.
- `type-system-reviewer` and `ir-backend-reviewer` sign off on all compiler,
  IR, backend, and runtime changes.
- `scripts/validate.py` passes unfiltered Debug and Release validation on all
  available target platforms; `0051` is marked `accepted` and
  `docs/impl/c-interop.md`, `docs/impl/runtime.md`, and
  `docs/impl/supported-features.md` are updated.

## Current state

- **Exists today:**
  - `@c_extern`, `@c_export`, and `@c_data` are implemented across frontend
    (`compiler/frontend/typechecking/native.cpp`, `compiler/frontend/platform.cpp`),
    IR (`compiler/ir/verifier/function.cpp`), and backend
    (`compiler/backend/native_types.cpp` `emitNativeExport`).
  - `compiler/frontend/parser.cpp` (`parseAttribute`) already parses
    zero-argument `@name()` attributes without grammar changes.
  - Runtime thread safety (`lib/Runtime/core/locks.joyeer`,
    [decision 0017](../decisions/0017-runtime-thread-safety.md)) uses OS
    sleeping locks keyed on `slot 11` and first-panic-wins on `slot 38`, with
    no per-thread TLS state; `slot 10` is currently free (`docs/impl/runtime.md`).
- **Missing:**
  - `NativeBindingKind::cCallback` and `@c_callback()` checking/lowering/emission.
  - `joyeer_intrinsic_c_callback_address(function:)` resolution, type checking,
    IR representation/verification, and backend lowering to the internal C-ABI
    adapter.
  - Runtime `joyeer_runtime_foreign_callback_acquire` / `release` API in a lazy
    archive member, packed `slot 11` CAS accounting in `threads.joyeer` and
    `foreign_callbacks.joyeer`, and `entry.joyeer` exit reporting.
  - Semantic restriction (`semantic-analysis.run-process-with-foreign-callbacks`)
    blocking `System.runProcess` / `System.startProcess` when
    `joyeer_intrinsic_c_callback_address` or
    `joyeer_runtime_foreign_callback_acquire` is used.
  - Tests, fixtures, and documentation updates.

## Todo

### Phase 1: Design and specification review

- [x] Draft `docs/decisions/0051-c-callbacks-and-foreign-threads.md`, normative
  spec updates (`specs/19-c-interop.md` §19.11, `specs/05-expressions.md`,
  `specs/11-annotations.md`, `specs/20-protocols.md`, `specs/21-concurrency.md`,
  `specs/appendix-c-grammar.md`), and this plan. Evidence: files written and
  cross-checked against compiler diagnostics and runtime static-slot layout.
- [x] Run `language-designer` review on decision `0051` and the spec draft, and
  resolve every design concern before writing code. Evidence: `language-designer`
  review completed; all 6 blockers (packed `slot 11`, normative `acquire`/`release`
  contract, 7 cross-chapter spec alignments, `runProcess` tracking of both
  intrinsic and `acquire`, `§19.11` anchor heading, exact diagnostic IDs) and
  all 3 open questions settled in `0051` and the spec.

### Phase 2: Runtime foreign-thread registration (`lib/Runtime/`)

- [x] Add failing runtime unit tests in `tests/unittests/runtime/` covering:
  acquire/release balance, limit enforcement (`JOYEER_MAX_FOREIGN_CALLBACKS` =
  65536 returning `JOYEER_FOREIGN_CALLBACK_LIMIT`), underflow panic without
  corrupting live Joyeer threads, independence from the 256-task limit,
  concurrent `slot 11` CAS churn, concurrent allocation/`print` from C-created
  OS threads without Joyeer `spawn`, and panic from a foreign thread. Evidence:
  `tests/unittests/runtime/thread_safety_test.cpp` (failed link before
  implementation; all pass after).
- [x] Declare `JOYEER_MAX_FOREIGN_CALLBACKS`, `JOYEER_FOREIGN_CALLBACK_LIMIT`,
  `joyeer_runtime_foreign_callback_acquire`, and
  `joyeer_runtime_foreign_callback_release` in
  `lib/Runtime/include/joyeer/runtime.h`. Evidence: `runtime.h` +
  `RuntimeThreadTests`.
- [x] Implement packed 64-bit `slot 11` CAS accounting in
  `lib/Runtime/core/threads.joyeer` (low 32 bits, limit 256) and new lazy
  archive member `lib/Runtime/core/foreign_callbacks.joyeer` (high 32 bits,
  limit 65536; wired in `lib/Runtime/CMakeLists.txt` including iOS archives),
  keeping `locks.joyeer` and `channels.joyeer` as a single 64-bit
  `atomicLoad(slot 11) != 0`, and update `lib/Runtime/core/entry.joyeer` to
  decode both 32-bit counts from one snapshot and report distinct errors.
  Evidence: `RuntimeThreadTests`, `RuntimeTestsThreadedMode`, and
  `JoyeerCInterop.ForeignCallbacksLeak*` pass in Debug and Release.
- [x] Add `RuntimeForeignCallbacksObjectSymbols` gate and update
  `tests/unittests/runtime/` symbol gates; confirm all runtime unit tests pass
  (including `RuntimeTestsThreadedMode`). Evidence: 28/28 runtime tests and
  symbol gates pass on macOS ARM64 Debug and Release.

### Phase 3: Frontend support for `@c_callback()` and `joyeer_intrinsic_c_callback_address`

- [x] Add failing compiler unit tests in
  `tests/unittests/compiler/cinterop_test.cpp` covering the full Phase 1
  rule-by-rule test matrix (`@c_callback()` declarations/signatures,
  authorization, core units, `@platform` selected/unselected variants, direct
  calls, public default expressions, function-value/`spawn` rejection,
  `joyeer_intrinsic_c_callback_address` target validation, trailing blocks,
  stray `&`/`consume` markers, deferred-ref suppression, shadowing, multi-file
  same-module, and `System.runProcess`/`startProcess` rejection). Evidence:
  `CompilerCInteropTests` (failed before implementation; all pass after).
- [x] Extend `NativeBindingKind` (`compiler/frontend/nativebinding.h`) with
  `cCallback`, update `compiler/frontend/platform.cpp`,
  `compiler/frontend/typechecking/native.cpp` (skipping `cCallback` in
  `validateNativeSymbols()`), `declarations.cpp`, `members.cpp`, `calls.cpp`,
  and `statements.cpp` to check `@c_callback()`. Evidence:
  `CompilerCInteropTests`, `CompilerPlatformTests`, `CompilerTypeCheckingTests`.
- [x] Register `joyeer_intrinsic_c_callback_address` in
  `compiler/frontend/nameresolution.cpp` and `compiler/frontend/intrinsics.h`,
  implement typed same-module target validation in
  `compiler/frontend/typechecking/native.cpp`, and record foreign-callback use
  spans (both `joyeer_intrinsic_c_callback_address` and
  `@c_extern(symbol: "joyeer_runtime_foreign_callback_acquire")`) in
  `TypeCheckedModel` for `semantic-analysis.run-process-with-foreign-callbacks`
  in `compiler/frontend/semanticanalysis.cpp`. Evidence:
  `CompilerCInteropTests` and `CompilerSemanticAnalysisTests`.

### Phase 4: IR, verifier, and LLVM backend emission

- [x] Add failing IR-lowering, IR-verifier (14 negative cases), and backend
  tests covering `cCallback` metadata, `cCallbackAddress` lowering, wire v30
  pins, and debug-info preservation. Evidence: `CompilerCInteropTests`,
  `IRModelTests`, `BackendAbiTests`, `CompilerCollectionRoleTests`,
  `CompilerDictRoleTests`.
- [x] Extend Joyeer IR (`compiler/ir/opcode.h`, `opcode.cpp`, `ir_wire.h` v30),
  textual dump (`compiler/ir/dump.cpp`), and the IR verifier
  (`compiler/ir/verifier/function.cpp`, `calls.cpp`, `instructions.cpp`,
  `internal.h`) for `NativeBindingKind::cCallback` and
  `Opcode::cCallbackAddress` in both `JoyeerCompilerCore` and `JoyeerBackend`.
  Evidence: `IRModelTests`, `BackendAbiTests`, `CompilerCInteropTests`.
- [x] Update `compiler/ir/lowering/intrinsics.cpp` to lower
  `joyeer_intrinsic_c_callback_address(function:)` with preserved source spans
  and debug scopes. Evidence: `IRLoweringTests`, `CompilerCInteropTests`.
- [x] Update `compiler/backend/native_types.cpp`, `native_functions.cpp`, and
  `native_ir.h` to emit internal-linkage C-ABI wrapper adapters
  (`@joyeer.c_callback.<id>`) with target narrow-integer attributes,
  `nounwind`, `UWTableKind::Async`, and `artificialWrapperDebug`. Evidence:
  `LLVMBackendTests`, `JoyeerCInterop.ForeignCallbacksOptimizedDebug` (`-O2 -gfull`).

### Phase 5: End-to-end C-interop fixtures and HAL validation

- [x] Add durable C-interop fixtures in `tests/c-interop/`
  (`native-foreign-callbacks.c`, `foreign-callbacks.joyeer`,
  `foreign-callbacks-peer.joyeer`, `verify-callback-symbols.cmake`) testing
  synchronous narrow-scalar/high-bit/float/double callbacks, `[UInt8]` C struct
  pointers, same-name private `@c_callback()` across two modules + `llvm-nm`
  internal-linkage symbol checks, concurrent foreign-thread allocations without
  `spawn`, foreign-thread channel wakeup without `channel deadlock`, foreign
  panic death test, and unreleased-source exit error across `Debug` (`-O0 -gfull`),
  `Optimized` (`-O2 -g0`), and `OptimizedDebug` (`-O2 -gfull`). Evidence: all
  12 `JoyeerCInterop.ForeignCallback*` tests pass in Debug and Release on
  macOS ARM64.
- [x] Optionally validate a thin Joyeer-callback slice in
  `example/remote-desktop/hal/` (e.g., `rd_decoder_macos.m` VideoToolbox decode
  callback) to confirm ergonomic fit on real macOS hardware APIs. Evidence:
  deleted `rd_decoder_macos.m` (409 lines -> pure Joyeer `decoder_macos.joyeer`
  using `@c_callback()` `onVtDecodeOutput`), moved `rd_host_macos.m`'s
  VideoToolbox encode output callback (`@c_callback()` `onVtEncodeOutput`),
  synthetic NV12 frame generation, keyboard/Unicode/scroll injection, aspect-fit
  mapping, and cursor un-premultiply into `host_hal.joyeer`, and shrunk
  `rd_tls_macos.c` from 699 -> 109 lines by moving TCP/poll/OpenSSL STARTTLS
  into `tls.joyeer`; verified with `remote_desktop.rdp.wire.tests`, Debug &
  Release `remote_desktop.rdp.e2e`, and Release `remote-desktop-rdp-server`.

### Phase 6: Reviews, documentation, and full platform validation

- [x] Run `type-system-reviewer` and `ir-backend-reviewer` separately from the
  author and address all findings. Evidence: both reviewers ran independently;
  all blockers fixed (public default expression authorization in
  `statements.cpp`, trailing block & receiver-marker checks on layout
  intrinsics, deferred-ref suppression on error paths, 14 negative IR verifier
  tests, strict C11 `nanosleep` + partial-creation join in
  `native-foreign-callbacks.c`, `-O2 -gfull` + narrow high-bit ABI tests, and
  `slot 11` CAS contention + live-task underflow tests).
- [ ] Run `scripts/validate.py` in Debug and Release on all target platforms
  (macOS ARM64, Windows x64/ARM64, Linux x86-64/AArch64) and record results.
  Partial: macOS ARM64 `python3 scripts/validate.py --llvm-root /opt/homebrew/opt/llvm --no-retry`
  passed 100% on 2026-12-12 (Debug build pass, Debug ctest 2428/2428, Debug
  fern test 7/7; Release build pass, Release ctest 2427/2427, Release fern
  test 7/7). Unrun: Windows and Linux hosts.
- [ ] Update `docs/impl/c-interop.md`, `docs/impl/runtime.md`,
  `docs/impl/backend.md`, `docs/impl/supported-features.md` (done), mark `0051`
  `accepted`, and retire this plan once cross-platform validation passes.

## Open questions

None — all three open questions were settled during the `language-designer`
review and recorded in [0051](../decisions/0051-c-callbacks-and-foreign-threads.md):
- Distinct diagnostic ID `semantic-analysis.run-process-with-foreign-callbacks`
  (emitting `run-process-with-tasks` once if `spawn` is also present).
- Raw C-ABI `acquire`/`release` in `joyeer/runtime.h` plus the canonical
  noncopyable `deinit` field-guard pattern in §19.11.3.
- Concurrent source limit `JOYEER_MAX_FOREIGN_CALLBACKS = 65536` packed in the
  high 32 bits of `slot 11`.

## Out of scope

- Public user-level C callbacks or C-ABI function types in ordinary (non-runtime)
  Joyeer modules.
- Cross-module `joyeer_intrinsic_c_callback_address` (same-module only in v1 to
  preserve true internal linkage).
- Capturing closures passed as C callbacks (closure state crosses explicitly via
  C `userData` / `refCon` scalars).
- By-value C structs, unions, Objective-C classes/protocols/blocks, or variadic
  C callbacks.
- Re-entry from asynchronous POSIX signal handlers (`SIGALRM`, `SIGINT`, etc.)
  or Windows APCs/SEH handlers.
- Retaining Joyeer borrowed `pointer:` buffers or managed handles across
  asynchronous C calls (§19.10 remains unchanged).

## Progress log

Newest first, one line per iteration.

- 2026-12-12: Validated real macOS hardware VideoToolbox `@c_callback()` encode
  and decode callbacks in `example/remote-desktop/hal/` (deleted
  `rd_decoder_macos.m`, moved VideoToolbox encode output callback/AVCC→Annex-B/
  synthetic NV12/CGEvent key+scroll/aspect-fit/cursor un-premultiply to
  `host_hal.joyeer`, and moved TCP/poll/OpenSSL STARTTLS from `rd_tls_macos.c`
  into `tls.joyeer`); Debug & Release `remote_desktop.rdp.e2e` and Release
  `remote-desktop-rdp-server` pass.
- 2026-12-11: Completed Phases 2–5 and Phase 6 reviews (`type-system-reviewer`
  and `ir-backend-reviewer`) plus all review fixes, implementation doc updates,
  and macOS ARM64 `scripts/validate.py` Debug & Release run (all new/modified
  tests pass; 11 unrelated pre-existing `main` failures reported; Windows/Linux
  validation and optional `example/remote-desktop/hal/` slice remain open).
- 2026-12-11: Completed Phase 1 `language-designer` review; settled packed
  `slot 11` layout, `JOYEER_MAX_FOREIGN_CALLBACKS = 65536`, distinct
  `run-process-with-foreign-callbacks` diagnostic, same-module callback target
  rule, lazy `runtime-foreign-callbacks` archive member, and cross-chapter spec
  alignments (`§5.6.1`, `§11.5`, `§19`, `§20`, `§21`). Moving to Phase 2.
- 2026-12-11: Created initial proposed plan, decision record 0051, and draft
  spec updates for `language-designer` review.
