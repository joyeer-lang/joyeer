# 0021: Authorized `@c_struct()`, `@c_indirect()`, and Darwin `--link-framework`

- Status: done (macOS ARM64 validated 2026-12-13; Windows/Linux native CI unrun on this host)
- Decisions: [0052](../decisions/0052-c-structs-indirect-calls-and-frameworks.md)
  (accepted provisional); builds on [0033](../decisions/0033-native-library-names.md),
  [0038](../decisions/0038-scoped-native-memory.md), and
  [0051](../decisions/0051-c-callbacks-and-foreign-threads.md)
- Spec: [§19 C Interoperation](../../specs/19-c-interop.md) (§19.2, §19.3,
  §19.4.3–19.4.7, §19.5, §19.7, §19.11–19.13),
  [§3.2–3.3](../../specs/03-declarations.md),
  [§5.6.1](../../specs/05-expressions.md#561-function-values-and-calls-through-them),
  [§11.4–11.5](../../specs/11-annotations.md#114-c-binding-annotations),
  [§20.4 / §20.7](../../specs/20-protocols.md),
  [§21.2.1](../../specs/21-concurrency.md#2121-the-target),
  [Appendix C](../../specs/appendix-c-grammar.md);
  [Fern manifest contract](../impl/fern.md)

## Goal

Complete the general-purpose restricted C interoperation boundary so authorized
native-binding modules can link Darwin frameworks directly (`--link-framework`
and Fern `native-frameworks`), pass and return C POD structs by value across
`@c_extern`/`@c_export`/`@c_callback()`/`@c_indirect()` (`@c_struct()` with
exact target C11 ABI including ARM64 HFA and indirect/`sret`), and invoke
arbitrary typed C function pointers (`@c_indirect()`, unlocking multi-signature
`objc_msgSend`, `dlsym` pointers, C vtables, and pure-Joyeer Clang Block
construction) — enabling macOS HALs like `example/remote-desktop/hal/` to
eliminate Objective-C/C shims.

## Definition of done

- `language-designer` has reviewed Decision `0052`, Plan `0021`, and the spec
  updates (`§19.12`, `§19.13`, cross-chapter references), with all blockers
  resolved before implementation.
- `joyeer` CLI (`--link-framework`) and `fern` (`native-frameworks` /
  `[native.macos].frameworks`) link Darwin frameworks cleanly with focused
  compiler + Fern tests.
- `@c_struct()` and `@c_indirect()` are implemented end-to-end across parser,
  `@platform`, name resolution, type checking, semantic analysis, Joyeer IR
  (`wire::version = 31`), IR verifier (both `JoyeerCompilerCore` and
  `JoyeerBackend`), and LLVM backend C ABI lowering across ARM64, SysV x86-64,
  and Windows x64.
- Focused unit tests (`tests/unittests/compiler/cinterop_test.cpp`,
  `opcode_test.cpp`, `backend_abi_test.c`, Fern tests) and real native
  C-interop fixtures (`tests/c-interop/`) verify by-value C structs (`CGPoint`-
  style 2×`Double` HFA, `CGRect`-style 4×`Double` HFA, `CMTime`-style 24B
  composite, small 1/2/4/8B structs, mixed int/float structs), `@c_indirect()`
  calls (including null-pointer trap), and macOS `-framework` + `objc_msgSend`
  + Clang stack block round-trips in Debug and Optimized profiles.
- `type-system-reviewer` and `ir-backend-reviewer` sign off on all frontend,
  IR, verifier, and backend changes.
- `scripts/validate.py` passes unfiltered Debug and Release validation on
  macOS ARM64 (with unrun Windows/Linux hosts explicitly noted), and
  `example/remote-desktop/hal/` demonstrates replacing `rd_host_macos.m` with
  pure Joyeer verified by `remote_desktop.rdp.e2e`.

## Current state

- **Exists today:**
  - `@c_extern`, `@c_export`, `@c_data`, and provisional `@c_callback()`
    (`0051`) with full scalar/buffer/pointer ABI and foreign-thread entry.
  - `--link-library`, `--link-lib`, `--link-path`, and Fern
    `native-libraries` / `native-libs` / `[native.<os>]` (`0033`).
  - `Parser::parseTopLevelItem()` already accepts attributes on `struct`
    declarations for prelude `@compiler_role`.
- **Missing:**
  - `--link-framework` in `joyeer` driver/linker and `native-frameworks` /
    `[native.<os>].frameworks` in Fern.
  - `@c_struct()` parsing, type checking, IR flag (`StructureDefinition::isCStruct`),
    IR verifier checks, and target C11 struct ABI lowering in LLVM backend.
  - `@c_indirect()` (`NativeBindingKind::cIndirect`), `@platform` companion
    checks, IR lowering/verification, null-pointer trap, and LLVM C indirect
    call emission.

## Todo

### Phase 1: Design and specification review

- [x] Draft `docs/decisions/0052-c-structs-indirect-calls-and-frameworks.md`,
  normative spec updates (`specs/19-c-interop.md` §19.12–19.13,
  `specs/03-declarations.md`, `specs/05-expressions.md`, `specs/11-annotations.md`,
  `specs/20-protocols.md`, `specs/21-concurrency.md`,
  `specs/appendix-c-grammar.md`), and this plan. Evidence: files written and
  aligned across chapters.
- [x] Run `language-designer` review on Decision `0052` and the spec draft,
  and resolve every blocker before writing code. Evidence: `language-designer`
  review completed; all 5 blockers resolved (`struct_decl` EBNF `attribute*`,
  intra-§19 consistency for core units/`Never`/`@c_callback()`, explicit `Void`
  field rejection in `@c_struct()`, single platform-explicit Fern spelling
  `[native.macos].frameworks` with documented `0033` revision for local
  `native-bindings = true` source modules, broken `#561` anchor + field
  offsets/size/alignment in `0052`) and all 3 open questions settled.

### Phase 2: Darwin `--link-framework` and Fern `[native.macos].frameworks`

- [x] Add failing compiler argument/linker tests and Fern manifest/plan tests
  for `--link-framework` (rejecting `.framework`, non-executable output,
  non-Darwin targets) and `[native.macos]` / `[native.ios]` `frameworks`.
  Evidence: `tests/unittests/compiler/modulearguments_test.cpp`,
  `tests/fern/verifyManifest.cmake`, `tests/fern/verifyPlans.cmake`.
- [x] Implement `--link-framework <name>` in `compiler/driver/arguments.cpp`,
  `compiler/driver/driver.cpp`, `compiler/codegen/linker.h`, and
  `compiler/codegen/linker.cpp` (emitting `-framework <name>` on Darwin and
  diagnosing non-Darwin targets / invalid names / non-executable output).
  Evidence: `ModuleArgumentsTest.*` and `JoyeerCInterop.DarwinObjCBlock*` pass.
- [x] Implement `[native.macos]` / `[native.ios]` `frameworks = [...]` (for
  `bin`/`test` and local `source` modules with `native-bindings = true`) in
  `tools/fern/manifest.joyeer`, `planner.joyeer`, and `remote_cache.joyeer`
  (collecting & deduplicating across `moduleClosure` order, rejecting in remote
  source-only packages), and verify with Fern unit/CLI tests.
  Evidence: all 21/21 `Fern.*` CTest suites pass.

### Phase 3: Authorized `@c_struct()` (Frontend, IR, Verifier, LLVM C ABI)

- [x] Add failing compiler unit tests (`cinterop_test.cpp`) for `@c_struct()`
  declarations (authorized only, zero args, non-empty, no `deinit`, no
  generics, no `linear`, scalar or nested `@c_struct()` fields only, cyclic
  rejection, usable in ordinary modules as a value type, admissible in
  `@c_extern`/`@c_export`/`@c_callback()`/`@c_indirect()`, structural symbol
  compatibility, and IR verifier negative cases).
  Evidence: `CInteropTest.AcceptsValidCStructsAndIndirectCalls`,
  `RejectsInvalidCStructDeclarationsAndFieldTypes`,
  `LowersVerifiesAndEmitsCStructsAndCIndirectCalls`,
  `RejectsCyclicAndEdgeCaseCStructsAndCIndirects`.
- [x] Allow `@c_struct()` on top-level `struct` in `compiler/frontend/parser.cpp`,
  validate in `compiler/frontend/typechecking/`, record `isCStruct` on
  `TypeCheckedModel` and `ir::StructureDefinition` (`wire::version = 31`), and
  enforce all invariants in `compiler/ir/verifier/`.
  Evidence: `CInteropTest.*`, `PlatformTest.*`, `ParserTest.*`, `BackendAbiTests` pass.
- [x] Implement target C11 struct ABI classification and marshalling in
  `compiler/backend/native_types.cpp` and `native_functions.cpp` (ARM64
  AAPCS64 HFA / <=8B i64 param / <=16B GP / >16B indirect & `sret`; Linux
  x86-64 SysV AMD64 eightbyte classification + register-budget `byval` & `sret`;
  Windows x64 1/2/4/8B GP / indirect & `sret`; `Bool` `i1`↔`i8` & `memset`
  padding zeroing) for imports, exports, callbacks, and indirect C calls.
  Evidence: `JoyeerCInterop.CStructsIndirect{Debug,Optimized,OptimizedDebug}` pass.

### Phase 4: Authorized `@c_indirect()` (Frontend, IR, Verifier, LLVM Backend)

- [x] Add failing compiler unit tests (`cinterop_test.cpp`) for `@c_indirect()`
  declarations (authorized only, bodyless, zero args + optional `pointer:`,
  first parameter `borrowing Int` not `pointer:`, remaining parameters & result
  following `@c_extern` + `@c_struct()` rules, `@platform` unselected checks,
  non-function-value, non-`spawn`-target, unauthorized call rejection, and
  negative IR verifier cases).
  Evidence: `CInteropTest.RejectsInvalidCIndirectDeclarationsAndUses` and
  `RejectsCyclicAndEdgeCaseCStructsAndCIndirects` pass.
- [x] Add `NativeBindingKind::cIndirect`, update `platform.cpp`,
  `typechecking/{native,declarations,members,statements}.cpp`, IR verifier
  (`function.cpp`), IR lowering, and LLVM backend C-ABI indirect call emission
  (reusing `Opcode::call`, with null-pointer trap and full target
  scalar/`@c_struct()` ABI).
  Evidence: `JoyeerCInterop.CStructsIndirect*` and `CIndirectNullTrap*` pass.

### Phase 5: Native C-interop E2E fixtures & `example/remote-desktop` validation

- [x] Add durable C-interop fixtures in `tests/c-interop/` verifying:
  1. By-value `@c_struct()` round-trips against C (`Small4`, `Odd3`, `MixedBool`,
     `Point2D` 2×`Double` HFA, `Rect4D` 4×`Double` HFA, `Float4`, `FloatDouble`,
     `FiveDoubles`, `Time24` + structurally compatible `Time24Alias` `sret`,
     `OuterPad`, stack-spilled `Small4`, register-straddling `Pair16`, `Pad24`
     `sret` padding `memcmp`) across `@c_extern`, `@c_export`, `@c_callback()`,
     and `@c_indirect()` in Debug (`-O0 -gfull`), Optimized (`-O2 -g0`), and
     OptimizedDebug (`-O2 -gfull`).
  2. `@c_indirect()` calling C function pointers (including null-pointer trap
     death test).
  3. macOS-only `--link-framework Foundation --link-framework CoreGraphics` +
     headless-safe `CGRectInset` + `objc_msgSend` (`NSString`) + Clang stack
     block invoking a Joyeer `@c_callback()` on GCD `dispatch_sync` with zero
     C/ObjC source files.
  Evidence: all 9 `JoyeerCInterop.{CStructsIndirect,CIndirectNullTrap,DarwinObjCBlock}*` tests pass.
- [x] Eliminate ALL remaining Objective-C and C source files in
  `example/remote-desktop/` (`rd_host_macos.m` 1,522 → 0 lines,
  `rd_decoder_macos.m` 409 → 0 lines, `rd_tls_macos.c` 699 → 0 lines; total
  2,630 → 0 lines of C/ObjC — 100% pure Joyeer!) using `@c_callback()`,
  `@c_struct()`, `@c_indirect()`, `[native.macos].frameworks`, pure-Joyeer
  Clang Stack Blocks, and `objc_allocateClassPair` (`host_macos_runtime.joyeer`
  + `host_hal.joyeer` + `decoder_macos.joyeer` + `tls.joyeer`).
  Evidence: Debug & Release `remote_desktop.rdp.e2e`, `remote_desktop.rdp.wire`,
  and Release `remote-desktop-rdp-server` all build and pass with zero `.c`/`.m`/`.h` files.

### Phase 6: Reviews, docs, and full platform validation

- [x] Run `type-system-reviewer` and `ir-backend-reviewer` separately from the
  author and resolve every finding (cyclic `@c_struct()` detection in frontend +
  verifier + backend, parser `@platform` on `struct` preservation & single-line
  `declarationColumn`, invalid `@c_struct()` erasure, Darwin ARM64 ≤8B `i64`
  param slots, SysV x86-64 register-budget `byval` spill & single-`Float` chunk,
  `declareNativeFunction` structural `sret`/`byval` compatibility, `-O0` `sret`
  `memset` padding zeroing, `Linker::link()` framework validation, and
  headless-safe `CGRectInset`).
- [x] Run `scripts/validate.py` in Debug and Release on macOS ARM64 (Windows
  x64/ARM64 and Linux x86-64/AArch64 native runs remain unrun on this macOS
  host). Evidence: Debug build ok, Debug ctest 2443/2443, Debug fern test 7/7;
  Release build ok, Release ctest 2442/2442, Release fern test 7/7.
- [x] Update `docs/impl/{c-interop,fern,supported-features}.md`.

## Open questions

None — all three open questions were settled during `language-designer` review
and recorded in [0052](../decisions/0052-c-structs-indirect-calls-and-frameworks.md):
- Any user-chosen label on the first (`borrowing Int`) parameter of `@c_indirect()`.
- Structural C-layout equality (`(native scalar representation, byte offset)` +
  total size & alignment) for `@c_struct()` in §19.3 symbol compatibility.
- Unconditional null-pointer trap (`null C function pointer`) on `@c_indirect()`
  after left-to-right argument evaluation.

## Out of scope

- Public/ordinary-module `@c_struct()` or `@c_indirect()`.
- C unions, bit-fields, flexible array members, packed/over-aligned attributes,
  or variadic `@c_indirect()` calls.
- First-class Objective-C syntax or compiler-synthesized Clang Blocks (both
  are expressed cleanly in library code using `@c_struct()`, `@c_indirect()`,
  `@c_callback()`, and `@c_data`).

## Progress log

Newest first, one line per iteration.

- 2026-12-13: Completed Phases 2–6: implemented `--link-framework` + Fern
  `[native.macos].frameworks`, `@c_struct()` (C11 ABI across ARM64/SysV/Win64),
  and `@c_indirect()`, resolved all `type-system-reviewer` and
  `ir-backend-reviewer` findings, verified 9 new native C-interop E2E fixtures,
  migrated `example/remote-desktop/hal` mouse/cursor/clipboard/frameworks to
  pure Joyeer (Debug & Release `rdp_e2e` green), and passed `scripts/validate.py`
  (Debug 2443/2443 + 7/7 fern; Release 2442/2442 + 7/7 fern).
- 2026-12-13: Completed Phase 1 `language-designer` review; settled all 5
  blockers and 3 open questions (single `[native.macos].frameworks` spelling,
  `struct_decl` EBNF, `Void` exclusion, `Bool` marshalling requirement,
  intra-§19 consistency). Moving to Phase 2.
- 2026-12-13: Created initial proposed plan 0021, decision record 0052, and
  draft spec updates (§19.12–19.13) for `language-designer` review.
