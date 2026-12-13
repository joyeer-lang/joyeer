## §19 C Interoperation

**Specification status:** this chapter defines the restricted C boundary in
the broader language design. It does not introduce a public pointer or
general-purpose unsafe system.

**Implementation status:** the authorized native implementation supports
`@c_extern`, `@c_export`, `@c_data`, and provisional `@c_callback()` (§19.11),
bodyless imports, C-callable scalar exports, all §19.4 scalar mappings,
restricted buffer imports (§19.4.3), bare byte pointers (§19.4.4), compiler
intrinsics (§19.4.5, §19.11.2), core-unit rules (§19.4.7), and runtime
foreign-thread callback registration (§19.11.3). Provisional `@c_struct()`
(§19.12) and `@c_indirect()` (§19.13) are specified below and not yet
implemented.
The example in §19.2 requires an explicitly authorized compilation context;
it is not an ordinary application program. Native platform acceptance is
recorded in the [C binding implementation](../docs/impl/c-interop.md).
Section 19.10 defines the limits of the supported memory adapters.

### 19.1 Scope and authorization

`@c_extern` imports a native function; `@c_export` provides a C-callable
definition written in Joyeer. Both select the configured target's ordinary
C calling convention. There is no `abi` argument or selection of another
calling convention.

Only compilation units explicitly selected by the toolchain for native
bindings may declare or directly call these bindings, including runtime
construction and optional native-backed source libraries. Authorization is
an explicit compilation input, not a property inferred from a path, module
name such as `Foundation`, visibility modifier, or annotation itself.
It is not inherited by importing an authorized unit, nor automatically
granted to that unit's dependencies. Ordinary code uses unannotated, checked
Joyeer APIs instead. This restriction does not establish an OS sandbox or
prove the safety of a native implementation.

The build interface that selects authorized units is an implementation
contract; this chapter does not invent a command-line flag, manifest field,
object-output mode, or separately linkable module facility.

### 19.2 Declarations and annotation arguments

```joyeer
@c_extern(symbol: "joyeer_native_identity")
func nativeIdentity(value: Int): Int

@c_export(symbol: "joyeer_rt_identity")
func runtimeIdentity(value: Int): Int {
    return nativeIdentity(value: value)
}
```

| Annotation | Definition provider | Function body |
|---|---|---|
| `@c_extern` | A native link input | Must be absent |
| `@c_export` | The annotated Joyeer function (external C symbol) | Required |
| `@c_data` | A native data symbol (§19.4.7) | Must be absent |
| `@c_callback` | The annotated Joyeer function (internal C adapter, provisional, §19.11) | Required |
| `@c_indirect` | Indirect C call through first `Int` address argument (provisional, §19.13) | Must be absent |

These function annotations precede any visibility modifier on a top-level free
function declaration (§3.2). Provisional `@c_struct()` precedes any visibility
modifier on a top-level `struct` declaration (§19.12). They are not permitted on
methods, initializers, accessors, enums, protocols, fields, or bindings. A
declaration may have at most one C binding annotation: repeats and combining any
two are errors.

`@c_extern`, `@c_export`, and `@c_data` each require a first named argument,
`symbol:`, whose value is a nonempty string literal. A `@c_extern` may then add
`pointer:` arguments, each a string literal naming one of its `[UInt8]`
parameters (§19.4.4). `@c_callback()` and `@c_struct()` take no arguments
(§19.11, §19.12). `@c_indirect()` takes no `symbol:` argument and may take
`pointer:` arguments naming `[UInt8]` parameters after its first parameter
(§19.13). Expressions,
inferred names, omitted arguments, duplicate `symbol:` arguments, and other
arguments, including `abi`, `library`, or a repeated signature, are errors. The decoded symbol must be an ASCII C
identifier: `[A-Za-z_][A-Za-z0-9_]*`. Embedded NUL, whitespace, and platform
linker decorations are not allowed.

Parameter types and the result type must be explicit. A unit result may be
written `: Void` or `: ()`, but it may not be omitted on a C binding. Parameter
names and labels follow §3.2.1. Scalar and provisional `@c_struct()` (§19.12)
parameters use default or explicit `borrowing`; `@c_extern` imports and
provisional `@c_indirect()` calls (§19.13) may also use the buffer access forms
in §19.4.3 and §19.4.4.
Defaults for argument values are not admitted. The function must satisfy
the signature rules in §19.4, §19.5, §19.12, and §19.13.

A bodyless declaration is valid only with `@c_extern`, `@c_data`, or
provisional `@c_indirect()`; an empty `{}` is
still a body and is invalid on an import or indirect call. Ordinary functions,
`@c_export`, and `@c_callback()` definitions require bodies. The declaration and attribute
productions are consolidated in [Appendix C](appendix-c-grammar.md).

### 19.3 Source calls and native symbols

The function declaration is the sole source signature. Joyeer calls use
its source name, argument labels, access rules, and declaration order.
Labels and internal parameter names are not part of the C ABI. A binding
does not require a second user-maintained signature file.

`symbol` names the C linkage identifier, not a module-qualified Joyeer name
or a raw object-file spelling. The backend applies the target's normal C
symbol decoration. For example, a target's object-file underscore prefix is
not included in `symbol: "joyeer_rt_identity"`. No overload suffix or
Joyeer-specific mangling is added to that C linkage name.

Joyeer visibility and C linkage are independent:

- `public` alone does not create a C export.
- `@c_export` does not make a Joyeer declaration `public`, create an import,
  or re-export source declarations.
- An internal or private Joyeer definition may supply a C entry point.
  Its C symbol is externally linkable even though Joyeer lookup still
  enforces its declared visibility and the authorization in §19.1.

For every native symbol visible in a compilation, all declarations must
agree on a normalized C ABI signature: calling convention, parameter count
and order, parameter representations, and result representation. Source
labels, internal names, and visibility do not affect this comparison.
Repeated compatible imports are allowed; incompatible imports are errors.
An import may refer to a compatible export, but there may be at most one
definition of that symbol in the linked program. Two Joyeer exports with the
same symbol are errors even if their signatures agree. Conflicts with
definitions supplied by native objects must also fail, not select a provider
silently.

Annotations do not change executable entry-point selection (§3.2.6).
They are not permitted on the Joyeer executable entry, and a C export may
not claim `main` or another entry symbol owned by the toolchain. Runtime
object construction does not turn a missing application entry into a valid
executable.

### 19.4 C scalar representations

The following are the complete by-value scalar representations for this
revision. They apply equally to imports and exports. These are ABI
representations, not new source aliases or promises about the ordinary
Joyeer calling convention.

| Joyeer type | C representation | Permitted positions |
|---|---|---|
| `Void` / `()` | `void` | Result only |
| `Bool` | C11 `_Bool` (`bool` from `<stdbool.h>`) | Parameter and result |
| `Int8` | `int8_t` | Parameter and result |
| `UInt8` | `uint8_t` | Parameter and result |
| `Int16` | `int16_t` | Parameter and result |
| `UInt16` | `uint16_t` | Parameter and result |
| `Int32` | `int32_t` | Parameter and result |
| `UInt32` | `uint32_t` | Parameter and result |
| `Int64`, `Int` | `int64_t` | Parameter and result |
| `UInt64`, `UInt` | `uint64_t` | Parameter and result |
| `Float` | C `float`, IEEE 754 binary32 | Parameter and result |
| `Double` | C `double`, IEEE 754 binary64 | Parameter and result |

An empty Joyeer parameter list denotes a fixed, zero-argument C prototype,
written `(void)` in C11. It is neither a `Void` parameter, an unspecified
parameter list, nor a variadic function.

#### 19.4.1 Target C data models

Bindings to C spelling rather than fixed-width typedefs must use the
representation selected for the actual target, not the build host:

| C type | 64-bit LP64 targets (Linux/macOS/iOS) | 64-bit LLP64 targets (Windows) |
|---|---|---|
| `signed char` / `unsigned char` | `Int8` / `UInt8` | `Int8` / `UInt8` |
| `short` / `unsigned short` | `Int16` / `UInt16` | `Int16` / `UInt16` |
| `int` / `unsigned int` | `Int32` / `UInt32` | `Int32` / `UInt32` |
| `long` / `unsigned long` | `Int64` / `UInt64` | `Int32` / `UInt32` |
| `long long` / `unsigned long long` | `Int64` / `UInt64` | `Int64` / `UInt64` |
| `size_t` | `UInt64` | `UInt64` |
| `ptrdiff_t` | `Int64` | `Int64` |

`Int` is always signed 64-bit, not C `int` or an address carrier (runtime units
may use it as one; see the last rule of §19.5). `UInt`
is always unsigned 64-bit, not a promise that every C unsigned type has that
width. The table does not add support for a new target or data model.

Plain C `char` maps to `Int8` when the target C implementation makes it
signed, and to `UInt8` when it makes it unsigned. Its signedness must be
established for the configured target and native build options; it must
not be inferred from the host or from the word `char`. Joyeer `Char` is a
Unicode scalar and is never the representation of C `char`.

Windows `BOOL` is a signed 32-bit integer and uses `Int32`, not `Bool`.
An explicit wrapper may interpret its zero/nonzero convention. A C typedef
is admissible only when its underlying type has one of the specified scalar
representations. Similar names or sizes do not establish compatibility for
an enum, aggregate, or pointer.

This boundary does not add C-specific source aliases such as `CInt`, `CLong`,
or `CChar`; those names are not reserved. A binding author must select the
target-correct fixed-width type or use a C shim with an explicit fixed-width
interface. Unknown target properties must be diagnosed rather than guessed.

#### 19.4.2 Calling convention requirements

The target C ABI governs register/stack passing, result locations, scalar
extension, and floating-point classification. In particular, small integers
and `_Bool` must use the target's required argument and result extension
rules; mapping every scalar to `Int` or assuming a raw LLVM `i1` convention
is not sufficient.

The source `borrowing` effect remains read-only access to the caller's value,
but a C scalar crosses the native boundary by value. It does not pass a
pointer to Joyeer storage or let C mutate the caller's binding. An export
must adapt its incoming C values to the ordinary Joyeer function semantics;
it must not expose incidental internal parameter or result layouts.

No implicit narrowing, sign change, integer/Boolean conversion, or
integer/floating conversion is performed to repair a mismatched signature.
Fixed-prototype calls do not apply variadic default promotions: `Float`
remains C `float`. `_Bool` represents only `false` and `true`; it is not
an arbitrary integer truth convention.

#### 19.4.3 Restricted buffer imports

`@c_extern` (and provisional `@c_indirect()`, §19.13) additionally admits borrowing `String`, `[UInt8]`, `[String]`,
and `[[UInt8]]`, and initializing `String`, `[UInt8]`, and `[String]`.
These are explicit adapter conventions, not general C aggregate or pointer
types. Results and `@c_export` / `@c_callback()` signatures remain scalar,
`Void`, or provisional `@c_struct()` (§19.12) only.
The array forms refer to the `array_type` role and its element type, never to the spelling
`Array` or to an arbitrary three-word struct. The same identity governs native entry arguments
`main(args: [String]): Int`, `String.utf8()` and the byte-pointer intrinsic below.

A borrowed buffer crosses as a read-only data pointer and signed 64-bit
count. Strings and byte arrays count bytes; lists count elements and expose
read-only runtime string/array descriptors. The native function must not
mutate, retain, or free descriptors or backing storage. No encoding conversion
or NUL terminator is implied. In particular, `String` is not a C string.

An initializing argument is passed by pointer to a caller-owned empty handle.
The caller must provide uninitialized mutable owning storage with `&`.
The adapter constructs a valid empty value before entering C. Native code
may replace that value only with runtime-owned storage through the designated
buffer assignment helpers, and must leave it initialized on every return,
including failure. The caller then owns its ordinary destruction obligation.
Foreign allocator storage must not be installed directly in such handles.

Exclusivity and initialization rules apply exactly as for ordinary Joyeer
calls. Native declarations for one symbol must agree on buffer shape and
access effect, not merely on the size of the flattened pointer arguments.
Descriptor layouts, helper names, and runtime revision matching are defined
in the [buffer ABI implementation contract](../docs/impl/c-interop.md#buffer-imports).
There is no source-level raw-pointer value, asynchronous retention, callback,
or general aggregate FFI in this extension.

#### 19.4.4 Bare byte pointers

A `@c_extern` import (or provisional `@c_indirect()` call, §19.13) may pass a `[UInt8]` parameter as a bare data pointer, with no count.
The annotation names it: `@c_extern(symbol: "ReadFile", pointer: "buffer")`
names the parameter whose label is `buffer`. Each `pointer:` argument names a
distinct parameter, and the parameter must be a `[UInt8]` that is borrowing or
`inout`. Without `pointer:`, a borrowed `[UInt8]` keeps the pointer-and-count
form of §19.4.3, and an `inout` `[UInt8]` is rejected.

For example, on supported POSIX targets `read` takes its byte limit as `size_t`:

```joyeer
@c_extern(symbol: "read", pointer: "buffer")
func nativeRead(descriptor: Int32, buffer: inout [UInt8], count: UInt64): Int64
```

A borrowed buffer crosses as `const uint8_t*`; an `inout` buffer as `uint8_t*`
to the array's own storage, which native code may write in place. The count of
bytes valid at that address is the array's `count`. The binding author must
bound any native access to those bytes, whether its extent is fixed by the
prototype or supplied as a scalar argument (§19.10). The native function must not
retain the pointer, resize the array, or write beyond the count, and the
compiler cannot check that it does not. An empty array may pass a null pointer.
No string terminator is implied; see §19.10 for explicit adapters.
Exclusivity and initialization rules for `inout` are those of
ordinary calls. Repeated declarations of one symbol must agree on which
parameters are bare pointers and on their access effects.

This lets a binding fill C structures laid out in a `[UInt8]` and read them back
with ordinary indexing. For explicit address and length arguments, see §19.10.
This form remains runtime-only and adds no source-level pointer value, address
arithmetic, or dereference.

#### 19.4.5 Compiler intrinsics

A C import whose symbol begins with `joyeer_intrinsic_` names a compiler
intrinsic. The compiler lowers it according to the table below and never
links a symbol with the intrinsic's name.
Every other rule for `@c_extern` applies unchanged: the declaration must be in
a unit authorized for native bindings, so ordinary programs cannot use these.
The symbol must be one of the table below, declared with exactly the listed
parameter and result types; anything else with the prefix is an error, and
`@c_export` of such a symbol is rejected. An address is an `Int`.
The Declaration column lists each `@c_extern` declaration's labeled parameters and
result in a shorthand; it is not a function type (§2.3.1), and intrinsics are not
function values (§5.6.1).

| Symbol | Declaration | Effect |
|---|---|---|
| `joyeer_intrinsic_address_of` | `(bytes: inout [UInt8]) -> Int`, with `pointer: "bytes"` | The address of the array's first element. The parameter must be `inout`: a borrowed array may be a constant in read-only memory, and a store through its address would be undefined |
| `joyeer_intrinsic_load_u8` / `_u16` / `_u32` / `_u64` | `(address: Int) -> UInt8` / `UInt16` / `UInt32` / `UInt64` | Little-endian load of that width |
| `joyeer_intrinsic_store_u8` / `_u16` / `_u32` / `_u64` | `(address: Int, value: UInt8` / `UInt16` / `UInt32` / `UInt64`) `-> Void` | Little-endian store of that width |
| `joyeer_intrinsic_atomic_add` | `(address: Int, delta: Int) -> Int` | Sequentially consistent add; returns the previous value |
| `joyeer_intrinsic_atomic_add_relaxed` | `(address: Int, delta: Int) -> Int` | Atomically adds modulo 2^64 and returns the previous value of the word. System scope, with no acquire, release, or sequentially consistent ordering |
| `joyeer_intrinsic_atomic_load` | `(address: Int) -> Int` | Sequentially consistent load of an 8-byte word |
| `joyeer_intrinsic_atomic_exchange` | `(address: Int, value: Int) -> Int` | Sequentially consistent exchange; stores `value` and returns the previous value |
| `joyeer_intrinsic_atomic_cmpxchg` | `(address: Int, expected: Int, desired: Int) -> Int` | Sequentially consistent compare-and-swap: stores `desired` if the word equals `expected`; returns the value found (so it succeeded when that equals `expected`) |
| `joyeer_intrinsic_call_void1` | `(function: Int, first: Int) -> Void` | Calls the C function at `function`, which returns void and takes one address argument, with the target's C calling convention |
| `joyeer_intrinsic_call_void2` | `(function: Int, first: Int, second: Int) -> Void` | The same for a function taking two address arguments |
| `joyeer_intrinsic_literal_address` | `(text: String) -> Int` | The address of the NUL-terminated constant data of the string literal given as `text`, which must be a literal. No `String` value is created and nothing is allocated; it and `symbol_address` are the only uses of a string literal a core unit (§19.4.7) may make |
| `joyeer_intrinsic_symbol_address` | `(name: String) -> Int` | The address of the function or data symbol named by the string literal given as `name`, which must be a literal (the same rules as `literal_address`). A function defined in the same program unit is taken directly; any other name is resolved by the linker, and nothing checks that it exists or what type it has. Used to store a runtime function as a callback |
| `joyeer_intrinsic_static_slot` | `(index: Int) -> Int` | The address of 8-byte, zero-initialized slot `index` of a 64-slot table shared by every unit in the program; an index outside `0..<64` traps (`static slot index out of range`). Slots are 8-byte aligned, so `atomic_add` applies. Slot ranges are assigned in the [runtime implementation notes](../docs/impl/runtime.md#static-slots) |
| `joyeer_intrinsic_memcpy` | `(destination: Int, source: Int, count: Int) -> Void` | Copies `count` bytes (taken as unsigned); the ranges must not overlap. No alignment is required. Lowers to LLVM's `memcpy`, so a small constant count becomes inline moves |
| `joyeer_intrinsic_memmove` | `(destination: Int, source: Int, count: Int) -> Void` | The same for ranges that may overlap |
| `joyeer_intrinsic_memset` | `(destination: Int, value: UInt8, count: Int) -> Void` | Stores `value` in `count` bytes |
| `joyeer_intrinsic_double_bits` | `(value: Double) -> UInt64` | The IEEE 754 bit pattern of `value` |
| `joyeer_intrinsic_float_bits` | `(value: Float) -> UInt32` | The IEEE 754 bit pattern of `value` |
| `joyeer_intrinsic_syscall` | `(number: Int, first: Int, second: Int, third: Int, fourth: Int, fifth: Int, sixth: Int) -> Int` | A Linux system call: `number` and the six arguments in the architecture's registers, the kernel's result returned unchanged (-4095 to -1 is a negated `errno`). Lowers to inline assembly (`syscall` on x86-64, `svc #0` on AArch64); it is a diagnostic on any other architecture, and only a Linux program can run it. [Decision 0011](../docs/decisions/0011-runtime-without-the-c-library.md) |
| `joyeer_intrinsic_target_architecture` | `() -> Int` | A constant: 1 for an x86-64 target, 2 for AArch64, 0 otherwise, so a runtime unit can choose the system call numbers of its architecture |
| `joyeer_intrinsic_darwin_fcntl_int` | `(descriptor: Int32, command: Int32, argument: Int32) -> Int32` | Calls Darwin `fcntl(int, int, ...)` with one C `int` vararg. Only for commands that take an `int` or no argument, such as the descriptor and status flags used by `System`. It is not a general variadic binding and only Darwin (`macos` and `ios`) uses it. |
| `joyeer_intrinsic_darwin_openat_mode` | `(path: inout [UInt8], descriptor: Int32, flags: Int32, mode: Int32) -> Int32` | Calls Darwin `openat(int, const char *, int, ...)` with one C `int` vararg for the promoted `mode_t`. `path` is a NUL-terminated byte pointer. Only Darwin (`macos` and `ios`) `System` uses it; this is not a general variadic binding. |
| `joyeer_intrinsic_string_data` | `(text: String) -> Int` | The address of the bytes of the borrowed `text`, as a C binding receives them; meaningful only while `text` is alive and unchanged. The collections prelude's String operations build on it ([0028](../docs/decisions/0028-ir-opcode-set.md)) |
| `joyeer_intrinsic_string_count` | `(text: String) -> Int` | The byte count of `text` |

The generic layout intrinsics (`joyeer_intrinsic_size_of`, `_align_of`,
`_move_in`, `_move_out`, `_destroy_at`, `_stack_slot`, `_needs_destroy`, `_callback_address`) and the C-callback address intrinsic (`joyeer_intrinsic_c_callback_address`, §19.11.2) are separate compiler-known families: they are not
`@c_extern` imports and need no declaration (§20.12.5, §19.11.2).

Non-atomic loads and stores need no alignment. The atomic operations require
initialized, live, 8-byte-aligned storage, writable for operations that
modify it. The relaxed add must not race plain or overlapping mixed-width
accesses. Neither atomic add checks for signed overflow (§5.2).
The operations assume a little-endian target; the supported targets are.
An address from `address_of` is meaningful only while the array it came
from is alive and unmodified in size, and the language does not track that.
Nothing checks that an address points at memory the program may access: these
operations can read and write anywhere, so a unit that uses them takes on the
obligations of C. They exist so that the runtime itself can be written in
Joyeer ([decision 0005](../docs/decisions/0005-runtime-unsafe-memory.md)); they add
no pointer type, no address arithmetic beyond `Int`, and no dereference syntax.

#### 19.4.6 Runtime bulk memory and system calls

The bulk-memory and Linux syscall intrinsics are listed in §19.4.5. Byte
comparison (`memcmp`) is not an intrinsic: LLVM has no inline form of it,
so a runtime unit that needs it uses a target-provided native binding.

#### 19.4.7 Core units, `Never` results, data symbols and the program entry point

A **core unit**, selected with `--runtime-core-module <name>` (which implies
`--runtime-module`), may use only `Bool`, the integer and floating types, `Void`,
`Never`, provisional `@c_struct()` types (§19.12), function types (§2.3.1) built
from those, and top-level scalar constants. `String`, arrays, dictionaries,
`Optional`, `Result` (ordinary prelude enums, §2.4, §2.5), other enums,
non-`@c_struct()` structs, `print` and string literals (other than as
the argument of the constant-data intrinsic) are reported as
`type-checking.managed-type-in-core-unit`, because each lowers to a call into the
runtime that the core unit is itself part of. None of this changes ordinary
programs.

A `@c_extern`, `@c_export`, or provisional `@c_indirect()` binding in any
runtime unit may have the result type `Never`. On an import or indirect call
it declares a C function that does not return (`exit`); the call is followed by
unreachable code and the declaration/call is `noreturn`. On an export it declares a
Joyeer function that never returns (the runtime's panic); the C-callable entry is
`noreturn` and does not return even if the body is mis-typed. `@c_callback()`
does not admit `Never` as a result type because C11 `_Noreturn` is not part of a
C function-pointer type (§19.11.1). Core units may also declare `@c_callback()`
functions, `@c_struct()` types, and `@c_indirect()` functions (with scalar /
`@c_struct()` / `Void` / `Never` signatures; managed buffers remain rejected as
`managed-type-in-core-unit`), and call `joyeer_intrinsic_c_callback_address`.

A **data symbol** is declared with `@c_data(symbol: "name")` on a bodyless
`func addressName(): Int` with no parameters: the function's value is the address
of that C data symbol, and nothing is called. It is a C import in every other
respect: authorized units only, the symbol must be a C identifier and not a
startup or intrinsic name, repeated declarations must agree, and one symbol
cannot be both a function (`@c_extern`) and a data symbol. For a C variable that
holds a pointer, such as glibc's `stdout`, the address yielded is the address of
the variable, so the pointer is read with the `load_u64` intrinsic.

Only a core unit may export the platform's program entry point:
`@c_export(symbol: "main")` or `"wmain"`, with the platform's C signature
(`Int32` argument count, then the `argv` address as an `Int`, returning `Int32`).
Every other startup symbol (`_start`, `mainCRTStartup`, `WinMain`, `DllMain`,
`joyeer_main` and the rest) stays rejected, in every unit. The IR carries a core
flag so that the verifier enforces this too. A program that links a Joyeer entry
point must not also link another one: the runtime archive is linked whole on
Windows.

### 19.5 Invalid signatures

All types and parameter effects not admitted by §19.4 are rejected at this
boundary. In particular:

- `Void` and `Never` parameters have no admitted C representation. `Void` is admitted as a result on every C binding; `Never` is admitted as a result on `@c_extern`, `@c_export`, and provisional `@c_indirect()` (§19.4.7, §19.13), not on `@c_callback()` (§19.11.1).
- `consuming` parameters are not substitutes for ownership transfer, and
  `inout` is admitted only for a `[UInt8]` named by `pointer:` (§19.4.4).
  `initializing` is restricted to §19.4.3's outputs.
- Other array forms, dictionaries, tuples, enums, `Optional`, `Result`, and
  ordinary (non-`@c_struct()`) structs have no implicit C ABI representation.
  Authorized `@c_struct()` aggregates are admitted by value under provisional
  §19.12.
- Neither `T?` nor `Optional<T>` denotes a nullable C value or address.
- Function values (§5.6.1) use the Joyeer calling convention and are not C
  function pointers; a function type is not admitted in a C binding. General
  typed C function-pointer parameters, variadic or unprototyped functions,
  unions, bit-fields, `long double`, complex numbers,
  vectors, and wider integers are not admitted. Authorized units may instead
  declare internal C-ABI callbacks (§19.11), by-value C POD structs (§19.12),
  and typed indirect C calls (§19.13).
- Native addresses and opaque handles that are actually pointers may not
  be disguised as `Int`, `UInt`, or another integer type. A native API whose
  handle is genuinely an integer may use its exact scalar representation;
  that does not supply resource lifetime or close semantics. Runtime units
  (§19.4.5) are the exception: they carry `FILE*`, `DIR*`, and other addresses
  as `Int` because they also own the matching close, and the compiler does not
  enforce this rule. Application code must not follow them.

In particular, `String` is not `char*`: its current implementation preserves
arbitrary bytes, including NUL and invalid UTF-8. Neither a string's storage
layout nor its longer-term text design grants a C-string conversion. An explicit
adapter must follow §19.10.

### 19.6 Ownership, errors, and control flow

Scalar imports and exports do not transfer ownership of managed storage,
allocate on behalf of the binding mechanism, or synthesize copy/destruction
obligations. Their implementations may still allocate, perform I/O, fail,
or have other side effects. No purity, thread-safety, retention, or error
contract is inferred from a symbol's spelling.

Native error conventions remain explicit. A checked Joyeer wrapper translates
status values into `Result` or other ordinary types; an annotation does not
automatically inspect `errno`, Windows last-error state, sentinel values, or
Boolean results. If a wrapper needs native error state, it must capture it
before cleanup or another native call can overwrite it.

Neither direction permits a C++ exception, `longjmp`, or other nonlocal
unwinding across Joyeer frames. Recoverable failures use the declared scalar
protocol and explicit wrappers. A Joyeer panic retains its defined fatal
behavior; it must not become a fabricated C success value or an exception
escaping into C. Asynchronous retention of managed Joyeer buffers remains
forbidden (§19.10). Entry from a foreign thread is permitted only under two
explicit protocols:

1. A function the runtime exports as a thread trampoline may be entered by a
   thread the runtime created through its thread API
   ([decision 0016](../docs/decisions/0016-thread-primitives.md)). Such a thread
   may allocate, print and panic ([decision 0017](../docs/decisions/0017-runtime-thread-safety.md)),
   and nothing unwinds across the thread boundary.
2. An authorized `@c_callback()` function may be entered from a foreign OS
   thread while a runtime foreign-callback registration is active under the
   provisional rules in §19.11.

The private Windows `System` read queue ([decision 0032](../docs/decisions/0032-tcp-read-queue.md))
passes addresses of its own fixed native records as scalar arguments to
overlapped Winsock calls. It keeps those records allocated until every
submitted completion has been dequeued, including after socket close.
This does not allow native retention of any managed `pointer:` buffer or
add an asynchronous binding or callback form.

The binding author must match the real native prototype and its behavioral
contract. Without a header importer, checking the Joyeer declaration and
finding a linker symbol cannot prove that the native definition agrees.
A native contract violation is not made safe or recoverable by the annotation.

### 19.7 Linking and toolchain responsibilities

Source declarations specify callable signatures and C symbols. The build
system supplies native objects, libraries, search paths, SDKs, target identity,
and any required archive extraction or dynamic-export policy. Neither
annotation locates a library, compiles C, imports a header, or adds a native
dependency to a module manifest.

Toolchains may accept a concrete library artifact, a logical library name and
search directories, or platform framework names (such as Darwin Mach-O
frameworks). Such inputs are build configuration, not part of a
Joyeer native declaration; they do not grant native-binding authorization.

The selected provider may be static or dynamically linked without changing
the declaration. Library selection and runtime search/deployment policy
belong to the build target. Explicit runtime loading and symbol lookup
(`dlopen` or `LoadLibrary`) are separate, unintroduced capabilities.

Missing required symbols, incompatible target inputs, and duplicate
definitions are failures. No stub, alternate algorithm, or success-shaped
fallback may mask a missing binding. An export creates a C-linkable entry
in its object; it does not by itself force an archive member to be retained
or a symbol to appear in a dynamic library's public export table.

Bindings lower to one typed native-binding model carrying import/export kind,
C ABI, symbol, parameter/result representations, and source/module identity.
Adding a binding with an already-supported signature must not require a new
compiler special case for that particular C function. Preserve source spans
for diagnostics and debugging through semantic checking, IR verification,
and native emission.

C ABI compatibility is target-specific. This chapter does not promise a
stable Joyeer binary-module ABI, a third-party runtime SDK, or identical
layouts across platforms.

### 19.8 Required diagnostics

Implementations must report invalid annotation names/arguments, unauthorized
use, invalid declaration placement or body presence, missing explicit types,
unsupported signatures, conflicting symbol signatures, and duplicate exports
as errors with source locations. Unknown semantic annotations must not be
silently ignored as metadata. Native link failures must also be surfaced.

An incremental implementation may support fewer scalar types than §19.4
while development proceeds, but must diagnose every unsupported type instead
of approximating its ABI. Its implementation documentation must identify that
subset; passing the initial `Int`/`Void` gate does not establish full chapter
support.

### 19.9 Specification examples

The identity example in §19.2 has these C11 prototypes:

```c
#include <stdint.h>

int64_t joyeer_native_identity(int64_t value);
int64_t joyeer_rt_identity(int64_t value);
```

The scalar boundary also admits these declarations in an authorized runtime context:

```joyeer
@c_extern(symbol: "joyeer_native_ready")
func nativeReady(): Bool

@c_extern(symbol: "joyeer_native_sample")
func nativeSample(value: Float, scale: Double): Double
```

Their C11 prototypes are:

```c
_Bool joyeer_native_ready(void);
double joyeer_native_sample(float value, double scale);
```

### 19.10 Scoped native memory

The existing authorized buffer forms and explicit wrappers are the native-memory
boundary ([decision 0038](../docs/decisions/0038-scoped-native-memory.md)). A
buffer adapter lends access to caller storage only for the call; it does not
pin the storage or grant the callee ownership. Joyeer enforces source access
and initialization, not the native prototype, extent, alignment, or lifetime.
The binding author is responsible for those parts of the native contract.

- **Address and length.** Use §19.4.3's fixed pointer and count convention when
  it matches the C prototype. Otherwise use a bare byte pointer (§19.4.4) or a C
  shim. Pass by-value lengths as explicit scalars in the required type, units,
  and position. A pointer to an in/out length uses a separate initialized
  `pointer:` buffer with exclusive access. There is no storable region or
  automatic argument reordering.
- **Writable bytes.** Lend an already initialized `[UInt8]` through an exclusive
  `pointer:` parameter. The wrapper must establish that the native write extent,
  measured in bytes, fits within the array's `count`, not its reserved capacity.
  This applies to fixed-size outputs and to lengths in other units. If native code
  reports a written prefix, use it only after interpreting the status and
  establishing its bound from the documented native guarantee or an explicit
  check. Report partial progress on error only if the native contract defines
  a valid prefix for that error and the Joyeer API reports it as such. A write
  does not resize the array or provide rollback. No adapter lends uninitialized
  byte storage or lets C set an array's initialized length.
- **Nullability.** An empty borrowed or bare buffer may pass a null data pointer;
  zero extent permits no dereference, regardless of the address. Emptiness is
  not a presence test and cannot select a null or non-null address. Where an
  API distinguishes absent from present-but-empty, a C shim can take a separate
  presence flag and select null or a suitable non-null address explicitly. An
  existing runtime-only address carrier may also supply the required address
  where §19.5 permits it. `Optional` does not represent a nullable C pointer.
- **Owned results.** Use the managed `initializing` outputs of §19.4.3 or copy
  into Joyeer-owned storage. An `initializing` output remains valid for
  destruction on every return. A foreign allocation cannot become a managed
  handle. When the native API transfers ownership, even on an error path, the
  adapter must arrange exactly one release with the matching deallocator. It
  releases the storage itself or explicitly transfers that obligation to a
  native resource owner; it never frees borrowed storage. Arbitrary owned
  pointer results and general output pointers are not admitted.
- **Resources.** A wrapper may keep a local token and close it itself. A checked API
  that exposes resource ownership hides the token in a noncopyable owner and
  publishes that owner only after successful acquisition. It distinguishes live
  tokens from absent or invalid ones according to the native API; a successful
  empty owner may have no token. A consuming close takes over the release
  obligation and disarms that release in the owner's destructor. It reports
  failure without reviving the owner or retrying a potentially recycled token,
  and must honor any remaining cleanup obligations of the native API.
  Destruction does not report close errors. See
  [owned files and directories](18-host.md#189-owned-sequential-files-and-directories).
- **Terminated strings.** When converting text, the wrapper selects the API's
  encoding, rejects a zero code unit in the encoded payload, and appends a
  single zero code unit in initialized storage. It may reuse storage already
  known to meet that contract, including suitable `literal_address` data
  (§19.4.5). Borrow bytes only for the call and use `inout` for mutable byte
  buffers. For native output, establish a valid readable extent and copy what
  is needed before that storage ceases to be valid. A retaining API needs
  separately owned native storage, not a retained Joyeer borrow. There is no
  implicit conversion; see [host path encoding](18-host.md#181-encoding-paths-and-ownership).

The runtime's existing `Int`-address intrinsics and internal address carriers
remain exceptions under §19.4.5 and §19.5. They do not introduce address types,
address-taking or dereference syntax, nullable pointer values, or a public
`unsafe` block. Neither the no-reference model ([§4.8](04-memory.md#48-no-reference-types))
nor the rejected C signatures in §19.5 change. Public typed C callbacks,
cross-thread borrows, and retention of managed buffers are not admitted by this
boundary. Authorized internal C callbacks and registered foreign-thread entry
are governed by §19.11. The runtime-only callback intrinsics (§19.4.5, §20.12.5)
and the thread and native-storage exceptions in §19.6 are unchanged.

### 19.11 C callbacks and foreign-thread entry

> **Provisional:** this section defines authorized C callbacks and
> foreign-thread re-entry ([decision 0051](../docs/decisions/0051-c-callbacks-and-foreign-threads.md)).
> Details remain subject to revision before implementation acceptance.

#### 19.11.1 `@c_callback()` declarations

An explicitly authorized native-binding compilation unit (§19.1), including a
core unit (§19.4.7), may annotate a top-level, non-generic free function with
`@c_callback()`:

```joyeer
@c_callback()
private func onNativeFrame(userData: Int, status: Int32, timestampNs: UInt64): Void {
    // Runs under the target C calling convention on entry.
}
```

Declaration rules:

- `@c_callback()` takes no arguments; any argument is an error
  (`type-checking.invalid-annotation`).
- It precedes any visibility modifier, requires a function body, and may not be
  combined with `@c_extern`, `@c_export`, `@c_data`, or `@c_indirect()`
  (`type-checking.invalid-annotation`, `type-checking.invalid-native-declaration`).
  It may be combined with `@platform(...)` in either order (§11.5).
- It is rejected on methods, initializers, generic functions
  (`type-checking.generic-native-binding`), and the root executable `main`
  (§3.2.6, `type-checking.invalid-native-declaration`).
- Parameter types and the result type must be explicit. Every parameter must
  use default or explicit `borrowing` access and either a §19.4 parameter
  scalar representation or a provisional `@c_struct()` (§19.12). The result
  type must be a §19.4 scalar representation, a provisional `@c_struct()`, or
  `Void` / `()`. Buffer adapters (§19.4.3), `pointer:` parameters (§19.4.4),
  `Never` results (`type-checking.unsupported-native-signature`), default
  parameter values (`type-checking.invalid-default-parameter`), `@collect`
  parameters (`type-checking.invalid-collect-parameter`), and `inout`,
  `consuming`, or `initializing` parameters
  (`type-checking.unsupported-native-signature`) are rejected.
- The compiler generates a C-ABI entry adapter with **internal linkage** (no
  exported C symbol and no cross-module symbol collision). Calling the function
  directly from Joyeer follows ordinary visibility and Joyeer calling rules
  within authorized native-binding units (§19.1); direct calls from
  unauthorized units are rejected (`type-checking.unauthorized-native-binding`).
- A `@c_callback()` function is not a Joyeer function value (§5.6.1,
  `type-checking.not-a-function-value`) and is not a valid `spawn` target
  (§21.2.1, `type-checking.spawn-target-unsupported`).

#### 19.11.2 Obtaining a callback address

In an authorized native-binding compilation unit, the compiler-known intrinsic
`joyeer_intrinsic_c_callback_address(function: target)` returns the `Int`
address of `target`'s internal C-ABI adapter:

```joyeer
let fnPtr: Int = joyeer_intrinsic_c_callback_address(function: onNativeFrame)
```

- `joyeer_intrinsic_c_callback_address` needs no `@c_extern` declaration;
  declaring `@c_extern(symbol: "joyeer_intrinsic_c_callback_address")` is
  rejected (§19.4.5). Using it outside an authorized unit is
  `type-checking.unauthorized-intrinsic`. It is not a function value (§5.6.1).
  As with other compiler-known intrinsics, a local or module declaration of the
  same name shadows it.
- `function:` must be a direct named reference (an identifier, optionally
  parenthesized) resolving to a visible `@c_callback()` function declared in
  the **same compilation unit** (same module). Variables, ordinary functions,
  `@c_extern`, `@c_export`, `@c_data`, `@c_indirect()`, methods, generic
  functions, and `@c_callback()` functions from another module are rejected
  (`type-checking.invalid-c-callback-target`). Restricting the target to the
  same module preserves true internal linkage under both whole-program and
  separate-object compilation.
- Calling `joyeer_intrinsic_c_callback_address(function: target)` inside a
  generic function in an authorized unit is valid (its target is non-generic
  and its result is `Int`).
- The returned `Int` address may be passed as a scalar argument to `@c_extern`
  or written into a native C structure laid out in a `[UInt8]` buffer (§19.4.4,
  §19.10).
- Without a C header importer, the compiler verifies that `target` is a valid
  `@c_callback()` adapter, but cannot verify that the receiving C API's
  expected function-pointer prototype matches `target`'s signature; the binding
  author remains responsible for exact ABI agreement.

#### 19.11.3 Foreign-thread entry and runtime registration

A `@c_callback()` may be invoked synchronously on the calling Joyeer thread, or
asynchronously on a foreign OS thread created by native code or an OS framework
(for example, a media encoder thread, dispatch queue, or threadpool worker),
subject to the following protocol:

1. **Registration before publication.** Before publishing a `@c_callback()`
   address to any native API that may invoke it from a foreign thread, the
   binding must call `joyeer_runtime_foreign_callback_acquire(): Int`
   (`int64_t joyeer_runtime_foreign_callback_acquire(void)` in
   `joyeer/runtime.h`). It atomically registers an active foreign callback
   source (enabling runtime locks even without `spawn`, independent of the
   256-task limit in §21.5) and returns `0` on success or
   `JOYEER_FOREIGN_CALLBACK_LIMIT` (`-1073741824`) if
   `JOYEER_MAX_FOREIGN_CALLBACKS` (`65536`) sources are already active. A
   failed `acquire` does not increment the count and must not be followed by
   `release`. A purely synchronous callback guaranteed to execute only on the
   calling Joyeer thread before the native call returns does not require
   registration.
2. **Synchronous drain before release.** After unregistering the callback and
   synchronously waiting until no further callback invocation can run on any
   foreign thread, the binding must call
   `joyeer_runtime_foreign_callback_release(): Void`
   (`void joyeer_runtime_foreign_callback_release(void)`). Calling `release`
   when no foreign callback source is active panics
   (`foreign callback release underflow`). Checked wrappers must pair `acquire`
   and `release` in a noncopyable `deinit` resource owner (§19.10). Because a
   struct's `deinit` runs before its stored fields are destroyed (§4.7), storing
   a small noncopyable registration guard as a field ensures native callbacks
   are stopped and drained in the owner's `deinit` before the guard calls
   `release`:

   ```joyeer
   private struct ForeignCallbackGuard {
       private var active: Bool
       deinit() {
           if self.active {
               nativeForeignCallbackRelease()
               &self.active = false
           }
       }
   }
   ```

3. **Process exit invariant.** Every acquired foreign callback source must be
   released before `main` returns. If any source remains active at process
   exit, the runtime writes
   `Joyeer runtime error: N foreign callback source(s) not released` to
   standard error and exits with status 1 before finalizing the
   allocation-balance check.
4. **Permitted operations on a foreign thread.** While a foreign callback
   source is active, an ordinary foreign OS thread running inside a
   `@c_callback()` may execute checked Joyeer code, allocate and free managed
   values, write to standard output via `print`, synchronize through
   thread-safe native or runtime primitives (including waking a Joyeer thread
   waiting on a channel, §21.9.3), and trigger `panic`. Concurrent invocations
   of the same `@c_callback()` on multiple foreign OS threads are permitted by
   the runtime; synchronizing access to shared `userData` state is the binding
   author's responsibility. A panic follows the first-panic-wins protocol
   ([decision 0017](../docs/decisions/0017-runtime-thread-safety.md)): it flushes
   once, parks concurrent threads at runtime locks, and exits with status 1
   without unwinding across C frames.
5. **Prohibited contexts and unwinding.**
   - Entry from an asynchronous POSIX signal handler or equivalent interrupt
     context is not permitted.
   - No C++ exception, Objective-C exception, or `longjmp` may unwind into or
     out of a `@c_callback()` frame.
   - Managed Joyeer buffers (`pointer:` or §19.4.3 borrows) must never be
     retained for asynchronous callback access (§19.10). Callback state crosses
     via scalar context parameters (such as an opaque generational handle or
     separately owned native record).
6. **Process launch restriction.** A program (root module and all source
   dependencies, regardless of reachability or generic instantiation) that uses
   `joyeer_intrinsic_c_callback_address` or declares/calls a
   `@c_extern(symbol: "joyeer_runtime_foreign_callback_acquire")` binding
   cannot call or take a function value of `System.runProcess` or
   `System.startProcess`
   (`semantic-analysis.run-process-with-foreign-callbacks`), matching the
   multi-threaded process-launch restriction of `spawn` (§21.6). If a program
   uses both `spawn` and foreign callbacks, `run-process-with-tasks` is
   reported once per process-launch use.

### 19.12 C structs (`@c_struct()`)

> **Provisional:** this section defines authorized by-value C POD structs
> ([decision 0052](../docs/decisions/0052-c-structs-indirect-calls-and-frameworks.md)).
> Details remain subject to revision before implementation acceptance.

An explicitly authorized native-binding compilation unit (§19.1), including a
core unit (§19.4.7), may annotate a top-level `struct` declaration with
`@c_struct()`:

```joyeer
@c_struct()
public struct CGPoint {
    public let x: Double
    public let y: Double
}

@c_struct()
public struct CGSize {
    public let width: Double
    public let height: Double
}

@c_struct()
public struct CGRect {
    public let origin: CGPoint
    public let size: CGSize
}
```

Declaration and layout rules:

- `@c_struct()` takes no arguments (`type-checking.invalid-annotation`) and
  precedes any visibility modifier on a top-level `struct` declaration.
  Repeating `@c_struct()`, combining it with `@platform(...)` or any other
  annotation, or placing `@c_struct()` on a function (or a function C
  annotation on a `struct`) is rejected (`type-checking.invalid-annotation`).
- Authorization: declaring `@c_struct()` outside an explicitly authorized
  native-binding unit is `type-checking.unauthorized-native-binding`.
- Restrictions: a `@c_struct()` must be non-generic
  (`type-checking.generic-native-binding`), non-`linear`, must not declare
  `deinit`, and must declare at least one stored field
  (`type-checking.invalid-native-declaration`).
- Field types: every stored field (whether `let` or `var`, `private`,
  `internal`, or `public`) must have either a §19.4 parameter-admitted C scalar
  type (`Bool`, `Int8`, `UInt8`, `Int16`, `UInt16`, `Int32`, `UInt32`, `Int64`,
  `Int`, `UInt64`, `UInt`, `Float`, `Double`) or another `@c_struct()` type
  (recursively acyclic). `Void` / `()`, `String`, `[T]`, `Dict`, `Optional`,
  `Result`, enums, function values, and non-`@c_struct()` structs are rejected
  (`type-checking.unsupported-native-signature`); `Never` fields remain
  `type-checking.never-field-type` and recursive layouts remain
  `type-checking.expanding-generic-recursion`.
- Layout: all stored fields (including `private` and `internal` fields) are
  laid out in declaration order using standard C11 natural alignment, interior
  padding, and tail padding to the struct's alignment. `Bool` fields cross C
  boundaries as C11 `_Bool` (1 byte, normalized to `0` or `1`).
- Ordinary Joyeer use: outside C boundaries, a `@c_struct()` is an ordinary
  copyable Joyeer `struct`. It may be `public`, have methods, conform to
  `Equatable`, and be constructed, copied, mutated, stored in arrays, and sent
  through `spawn`/channels by unauthorized modules without granting native-
  binding authorization.
- C ABI admissibility: a `@c_struct()` is admitted as a `borrowing` parameter
  and as a result on `@c_extern`, `@c_export`, `@c_callback()`, and
  `@c_indirect()`. `inout`, `consuming`, `initializing`, and `pointer:` are not
  admitted on `@c_struct()` parameters
  (`type-checking.unsupported-native-signature`). The backend lowers each
  `@c_struct()` parameter and result according to the target platform's C11
  struct calling convention (ARM64 AAPCS64 HFA / <=16B GP / >16B indirect &
  `sret`; Linux x86-64 SysV AMD64 eightbyte classification / `byval` & `sret`;
  Windows x64 power-of-two 1/2/4/8B GP / indirect & `sret`).
- Symbol compatibility (§19.3): repeated declarations of one C symbol agree on
  a `@c_struct()` position when both sides are `@c_struct()` types with
  identical flattened `(native scalar representation, byte offset)` sequences,
  total byte size, and alignment (`type-checking.conflicting-native-symbol`
  otherwise).

### 19.13 Indirect C calls (`@c_indirect()`)

> **Provisional:** this section defines authorized typed indirect C calls
> ([decision 0052](../docs/decisions/0052-c-structs-indirect-calls-and-frameworks.md)).
> Details remain subject to revision before implementation acceptance.

An explicitly authorized native-binding compilation unit (§19.1), including a
core unit (§19.4.7), may declare a top-level, non-generic, bodyless free
function with `@c_indirect()`:

```joyeer
@c_indirect()
private func msgSendRect(fn: Int, receiver: Int, selector: Int): CGRect
```

Declaration and call rules:

- `@c_indirect()` precedes any visibility modifier, must not have a body
  (`type-checking.invalid-native-declaration`), is rejected on root `main`
  (`type-checking.invalid-native-declaration`) and generic functions
  (`type-checking.generic-native-binding`), and may not be combined with
  `@c_extern`, `@c_export`, `@c_data`, or `@c_callback()`
  (`type-checking.invalid-annotation`). It may be combined with
  `@platform(...)` in either order (§11.5).
- Arguments on `@c_indirect()`: no `symbol:` argument is allowed. Optional
  `pointer: "label"` arguments may name distinct borrowing or `inout` `[UInt8]`
  parameters (§19.4.4) after the first parameter. Any other argument, unknown
  parameter label, or duplicate `pointer:` is `type-checking.invalid-annotation`.
- First parameter: a `@c_indirect()` function must declare at least one
  parameter (`type-checking.invalid-native-declaration`). The first parameter
  may have any source label, must have `borrowing` access and exact type `Int`
  (the C function pointer address), and must not be named by `pointer:`
  (`type-checking.unsupported-native-signature`). A single-parameter
  `@c_indirect()` calls a fixed zero-argument C11 `(void)` prototype.
- Remaining parameters and result: all parameters after the first and the
  explicit result type obey the exact admissibility rules of `@c_extern`
  (§19.4 scalars, §19.4.3/§19.4.4 buffers/bare byte pointers, §19.12
  `@c_struct()` by value, and scalar / `@c_struct()` / `Void` / `Never`
  results; `@c_indirect()` always invokes a fixed-prototype, non-variadic C
  function with no default promotions). Default parameter values
  (`type-checking.invalid-default-parameter`) and `@collect`
  (`type-checking.invalid-collect-parameter`) are rejected.
- Authorization and usage: declarations and direct calls are permitted only in
  authorized units (`type-checking.unauthorized-native-binding`), and calling
  a `@c_indirect()` inside a `public` default expression is rejected
  (`type-checking.inaccessible-default-expression`). A `@c_indirect()`
  declaration is not a Joyeer function value (§5.6.1,
  `type-checking.not-a-function-value`), is not a valid `spawn` target
  (§21.2.1, `type-checking.spawn-target-unsupported`), is not a valid
  `joyeer_intrinsic_c_callback_address` target (§19.11.2,
  `type-checking.invalid-c-callback-target`), and does not participate in
  §19.3's external C symbol table.
- Runtime semantics: arguments evaluate left-to-right (§5.6). If the first
  argument (`fn`) is `0`, the program traps (`null C function pointer`) before
  performing any C jump. Otherwise, the backend calls `fn` directly using the
  target's C calling convention with the remaining arguments and returns the C
  result. The binding author remains responsible for ensuring `fn` points to a
  compatible C function.
