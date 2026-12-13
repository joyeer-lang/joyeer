# 0052: Authorized by-value C structs, indirect C calls, and Darwin framework linking

- Status: accepted (provisional; implemented & validated on macOS ARM64) (2026-12-13)
- Spec: [§19.12 C structs (`@c_struct()`)](../../specs/19-c-interop.md#1912-c-structs-c_struct),
  [§19.13 Indirect C calls (`@c_indirect()`)](../../specs/19-c-interop.md#1913-indirect-c-calls-c_indirect),
  [§19.7 Linking and toolchain responsibilities](../../specs/19-c-interop.md#197-linking-and-toolchain-responsibilities) (provisional)

## Context

With [decision 0051](0051-c-callbacks-and-foreign-threads.md) (`@c_callback()`
and foreign-thread entry), authorized Joyeer HAL modules can implement C
callbacks directly in Joyeer and eliminate large parts of C/ObjC shims. Three
remaining general C/platform-ABI gaps still force native platform HALs (such as
`example/remote-desktop/hal/native/rd_host_macos.m`) to maintain Objective-C or
C shims:

1. **By-value C structs (`§19.5`):** OS and media C APIs pass and return small
   plain-data structs by value — e.g. Apple `CGPoint` / `CGSize` (2×`Double`,
   ARM64 HFA in `d0..d1`), `CGRect` (4×`Double`, ARM64 HFA in `d0..d3`), and
   `CMTime` (24 bytes, passed indirectly on ARM64 / `byval` on SysV x86-64 / by
   pointer on Win64). Without by-value C struct support, Joyeer cannot call
   `CGDisplayBounds`, `CGEventCreateMouseEvent`, `CGContextDrawImage`, or
   `VTCompressionSessionEncodeFrame` directly.
2. **Multi-signature indirect C calls (`§19.3`, `§19.5`):** Calling a C
   function pointer held as an `Int` — such as `objc_msgSend` (which requires
   casting one C symbol to each target ObjC selector's exact prototype),
   `dlsym`-resolved symbols (`CGSCurrentCursorSeed`), COM/vtable entries, or
   loaded graphics function pointers — currently fails because `§19.3` allows
   only one C ABI signature per imported symbol and `§19.4.5` provides only
   `joyeer_intrinsic_call_void1` / `_void2`.
3. **Darwin framework linking (`§19.7`):** `joyeer` accepts `--link-library`
   and `--link-lib`, and Fern accepts `native-libraries` / `native-libs`, but
   neither can pass Mach-O `-framework <Name>` to `ld64.lld`. Today, macOS
   modules rely on compiling a dummy `.m` file with Clang `-fmodules` to emit
   `LC_LINKER_OPTION` framework directives.

Notice that once these three general-purpose, platform-neutral capabilities
exist — alongside existing `@c_data` (`_NSConcreteStackBlock`), `@c_callback()`,
and `joyeer_intrinsic_c_callback_address` — Darwin HAL modules can construct
ABI-exact Clang stack blocks and dispatch Objective-C messages directly in
authorized Joyeer without adding Objective-C syntax, Clang Block syntax, or
Apple-specific language rules to Joyeer.

Constraints:

- **Authorization isolation (`§19.1`):** `@c_struct()` and `@c_indirect()` are
  valid only in explicitly authorized native-binding compilation units
  (`--runtime-module` / `native-bindings = true`). Ordinary application code
  stays free of raw pointers, C ABI types, and public `unsafe`.
- **Zero syntax bloat:** both `@c_struct()` and `@c_indirect()` use the
  existing empty-argument attribute production (`@identifier()`), matching
  `@c_callback()` and `@compiler_transfer()`.
- **Exact target C11 ABI across all 64-bit targets:** ARM64 (macOS/iOS/Linux/
  Windows AAPCS64, including HFA and >16B indirect/sret), Linux x86-64 (SysV
  AMD64 eightbyte INTEGER/SSE classification + `byval`/`sret`), and Windows x64
  (power-of-two 1/2/4/8B GP register vs. indirect/`sret`).
- **Deterministic destruction and value semantics:** `@c_struct()` admits only
  plain copyable C-compatible data (scalars and nested `@c_struct()` fields, no
  `deinit`, no `linear`, no managed handles).

## Options considered

1. **Allow arbitrary Joyeer structs across `@c_extern` without an annotation.**
   - *Cons:* couples ordinary Joyeer struct layout optimizations to C ABI
     forever, silently admits non-C fields or reordered fields, and makes C ABI
     boundaries invisible to human/AI reviewers.
   - *Rejected.*
2. **Add `@c_struct()` on plain-data structs in authorized units (§19.12).**
   - *Pros:* explicitly marks C-layout POD structs (`C` field-order layout with
     standard C alignment/padding), restricts fields to §19.4 scalars and nested
     `@c_struct()` types, forbids `deinit`/generics/empty structs, and lets a
     `@c_struct()` still act as an ordinary copyable Joyeer value type
     everywhere (including `public` APIs and `Equatable`).
   - *Chosen.*
3. **Add `alias:` on `@c_extern` to import the same C symbol under multiple
   signatures vs. add `@c_indirect()` for calling any C function-pointer `Int`.**
   - `alias:` on `@c_extern` weakens §19.3's single-signature-per-symbol safety
     check for all symbols, and still cannot call `dlsym` or C vtable pointers.
   - `@c_indirect()` keeps §19.3's single-signature check intact for every
     `@c_extern`/`@c_export` symbol, while declaring a bodyless typed C call
     stub whose first parameter (`borrowing Int`) is the target C function
     address (from `symbol_address("objc_msgSend")`, `dlsym`, or a C struct
     vtable) and whose remaining parameters and result use the full §19.4 +
     §19.12 C ABI.
   - *Chosen: `@c_indirect()`.*
4. **Add native Objective-C / Clang Block syntax to Joyeer.**
   - *Cons:* couples a general-purpose cross-platform language to one vendor's
     runtime, violates Joyeer's minimalism, and adds large parser/type-checker/
     backend complexity.
   - *Rejected.* With `@c_struct()`, `@c_indirect()`, `@c_callback()`,
     `@c_data`, and `--link-framework`, Darwin ObjC/Block interop is a pure
     library concern in authorized HAL modules.

## Decision

1. **Authorized `@c_struct()` (§19.12, provisional):**
   - Placed before visibility on a top-level, non-generic, non-`linear`
     `struct` declaration in an explicitly authorized native-binding compilation
     unit (`--runtime-module`, including `--runtime-core-module`).
   - Takes zero annotation arguments (`@c_struct()`); any argument is
     `type-checking.invalid-annotation`.
   - Must have at least one stored field (empty structs are rejected because
     C11 does not standardize zero-sized structs and C/C++ ABIs diverge).
   - Must not declare `deinit` (must be trivial C POD data).
   - Every stored field must have a §19.4 parameter-admitted C scalar type
     (`Bool`, signed/unsigned 8/16/32/64-bit integers, `Int`/`UInt`, `Float`,
     `Double`) or another `@c_struct()` type (no cycles, no `Void`/`()`, no
     managed types, no enums, no function values, no non-`@c_struct()`
     structs). `Bool` fields cross C boundaries as normalized C11 `_Bool`
     (1 byte, `0` or `1`, zero-extended going Joyeer → C and tested nonzero
     going C → Joyeer).
   - Layout matches C11 struct layout in declaration order (natural field
     alignment and tail padding to struct alignment).
   - A `@c_struct()` is an ordinary copyable Joyeer `struct` in all other
     respects (may be `public`, may have methods, may conform to `Equatable`,
     and may be used by ordinary unauthorized modules as a plain value type).
   - Crossing a C ABI boundary (`@c_extern`, `@c_export`, `@c_callback()`,
     `@c_indirect()`) admits `borrowing` `@c_struct()` parameters and
     `@c_struct()` results by value, lowered according to the target's C11
     struct ABI (ARM64 AAPCS64 HFA / <=16B GP / >16B indirect & `sret`; Linux
     x86-64 SysV AMD64 eightbyte classification / `byval` & `sret`; Windows x64
     1/2/4/8B integer / indirect & `sret`).
   - Repeated declarations of one C symbol (§19.3) require structural C-layout
     compatibility for `@c_struct()` parameters and results: identical
     flattened `(native scalar representation, byte offset)` sequences, total
     byte size, and alignment (`type-checking.conflicting-native-symbol`
     otherwise).

2. **Authorized `@c_indirect()` (§19.13, provisional):**
   - Placed before visibility on a top-level, non-generic, bodyless free
     function declaration in an explicitly authorized native-binding compilation
     unit (`--runtime-module`, including `--runtime-core-module`).
   - Takes zero annotation arguments (`@c_indirect()`), optionally followed by
     `pointer: "label"` arguments naming borrowing/`inout` `[UInt8]` parameters
     (matching `@c_extern` §19.4.4, except no `symbol:` argument).
   - Mutually exclusive with `@c_extern`, `@c_export`, `@c_data`, and
     `@c_callback()`; may be combined with `@platform(...)` in either order
     (§11.5). Rejected on root `main`, methods, initializers, and generic
     functions.
   - Must have at least one parameter. The **first parameter** may have any
     source label, must be `borrowing Int` (exact `Int`, the C function pointer
     address), and must not be named by `pointer:`. Remaining parameters and the
     explicit result type follow the same admissibility rules as `@c_extern`
     (§19.4 scalars, §19.4.3/§19.4.4 buffers/bare byte pointers, §19.12
     `@c_struct()` by value, and scalar / `@c_struct()` / `Void` / `Never`
     results; always fixed-prototype non-variadic).
   - Not callable from unauthorized units (`type-checking.unauthorized-native-binding`),
     not a function value (`type-checking.not-a-function-value`), and not a
     `spawn` target (`type-checking.spawn-target-unsupported`).
   - Lowers to a verified runtime-only IR call (`call` to a `cIndirect`
     function) that evaluates arguments left-to-right, traps unconditionally on
     `arg0 == 0` (`null C function pointer`), and otherwise calls
     `inttoptr(arg0)` with the target's C calling convention and exact
     parameter/result attributes (including `signext`/`zeroext`, `noreturn`,
     and `@c_struct()` HFA/`byval`/`sret` marshalling).

3. **Darwin framework linking (`--link-framework` and Fern `[native.macos]` / `[native.ios]` `frameworks`):**
   - `joyeer` CLI adds repeatable `--link-framework <name>` (requires `-o`
     executable output; validates `<name>` starts with an ASCII letter or digit
     and contains only ASCII letters, digits, `_`, `+`, `-` — explicitly
     rejecting `.` such as `Foundation.framework` with a helpful hint — and
     rejects non-Darwin targets with `driver.native-library-error`). On Darwin,
     forwards `-framework`, `<name>` to `ld64.lld` in supplied order.
   - **Single platform-explicit Fern spelling (revising [decision 0033](0033-native-library-names.md)):**
     Fern adds `frameworks = [...]` **only** under `[native.macos]` (and
     parsed-for-validation `[native.ios]`, which also accepts `libs`/`search`
     but stays inactive until Fern adds iOS target builds) — no `[module].native-frameworks`
     key, because frameworks are Darwin-only. Revising decision `0033`'s
     `bin`/`test`-only rule specifically for `frameworks`, local `source`
     modules with `native-bindings = true` (in addition to `bin`/`test`
     modules) may declare `[native.macos]` / `[native.ios]` `frameworks = [...]`.
     `planner.joyeer` collects active `frameworks` across the deterministic
     `moduleClosure` order, deduplicating by first occurrence, and forwards
     `--link-framework <name>` when linking executables on macOS. Remote
     source-only packages reject `frameworks` just like `native-libs`.

## Consequences

- **Easier:** macOS/iOS HALs (like `example/remote-desktop/hal/`) can call
  `CoreGraphics`, `CoreMedia`, `VideoToolbox`, `AppKit`, `Foundation`, and
  `ScreenCaptureKit` directly from authorized Joyeer — including by-value
  `CGPoint`/`CGSize`/`CGRect`/`CMTime`, multi-signature `objc_msgSend`,
  `dlsym` pointers, Clang stack blocks over `@c_callback()`, and direct
  `-framework` linking without dummy `.m` files.
- **Unchanged:** ordinary Joyeer code sees zero new syntax, zero pointers,
  zero ObjC/Block rules, and zero runtime overhead.
- **Harder / verification duty:** LLVM backend C-struct ABI lowering must be
  tested against host Clang on all 64-bit targets (ARM64 HFA, >16B indirect/
  sret, SysV x86-64, Windows x64) via C-interop round-trip fixtures.
- **Wire version:** adding `isCStruct` to `ir::StructureDefinition` and
  `NativeBindingKind::cIndirect` (reusing `Opcode::call`) bumps `wire::version`
  from `30` to `31`.

## Evidence

- `example/remote-desktop/hal/native/rd_host_macos.m` (1,245 lines) remained
  native exclusively because of by-value `CGRect`/`CGPoint`/`NSSize`/`CMTime`,
  multi-signature `objc_msgSend`, Clang Blocks for `ScreenCaptureKit`, and
  `-fmodules` `LC_LINKER_OPTION` framework linking.
- `compiler/frontend/parser.cpp:272` already parses attributes before `struct`
  declarations (`@compiler_role`), so admitting `@c_struct()` on top-level
  `struct` requires minimal parser change.
- `compiler/codegen/linker.cpp` and `tools/fern/{manifest,planner}.joyeer`
  already support logical native library names and `[native.<os>]` tables
  ([decision 0033](0033-native-library-names.md)).
