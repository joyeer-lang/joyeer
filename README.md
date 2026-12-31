# Joyeer

**Joyeer** is a general-purpose programming language designed to be **fast,
lean, and simple**.

It compiles directly to native code with value semantics, deterministic
destruction, and no garbage collector — built to create modern, lightweight
replacements for legacy software.

> **Status:** Early, active development. The [language specification](specs/README.md)
> defines the target design; see [implemented features](docs/impl/supported-features.md)
> for what the compiler supports today. Supported hosts: Windows (x64/ARM64),
> Linux, and macOS (ARM64).

## Why Joyeer

- **High performance** — Compiles directly to native code, with predictable
  memory layout, zero-cost abstractions, and share-nothing concurrency (`spawn`
  and bounded channels).
- **Low memory** — Value semantics by default, deterministic destruction
  (`deinit`), no garbage collector, and no hidden reference counting or heavy
  runtime.
- **Simple** — One clear way to do things. Explicit mutation (`&`) and ownership
  transfer (`consume`), mandatory parameter labels, strong static types, and
  `Optional`/`Result` error handling — easy to read and review, whether written
  by humans or AI.

## A quick taste

```joyeer
struct Account {
    let owner: String
    var balance: Int
}

func deposit(account: inout Account, amount: Int): Result<Int, String> {
    if amount <= 0 {
        return .Err("amount must be positive")
    }
    &account.balance = account.balance + amount
    return .Ok(account.balance)
}

func archive(account: consuming Account): String {
    return "\(account.owner): \(account.balance)"
}

func main() {
    var account = Account(owner: "Ada", balance: 100)
    match deposit(account: &account, amount: 50) {
        .Ok(balance) => print(value: balance),
        .Err(message) => print(value: message),
    }
    let summary = archive(account: consume account)
    print(value: summary)
}
```

## Quick start

Prebuilt binaries are not published yet. Build from source and install `joyeer`
and `fern` locally by following the [building guide](docs/building.md).

Create and run a project with `fern`:

```bash
fern init hello-project --name hello.app
cd hello-project
fern run
```

Common commands:

| Command | Purpose |
|---|---|
| `fern check` | Type-check and analyze the project without linking |
| `fern build --release` | Build an optimized native executable |
| `fern test` | Build and run test modules |
| `joyeer -o hello hello.joyeer` | Compile a single source file directly |

See the [fern guide](docs/impl/fern.md) for workspaces and manifests, and the
[compiler CLI reference](docs/impl/backend.md#2-cli) for compiler flags.

## Examples

- [`joyeer-remote-desktop`](https://github.com/joyeer-lang/joyeer-remote-desktop) —
  macOS Remote Desktop (RDP) server written in Joyeer
- [`example/web-server/`](example/web-server/README.md) — concurrent Markdown
  web server using worker tasks, channels, and TCP networking
- [`example/ui-gallery/`](example/ui-gallery/README.md) — GPU-rendered desktop
  UI showcase (`lib/UI/`)
- [`tools/moss-code/`](tools/moss-code/README.md) — native GPU-rendered
  JVM decompiler and AI workbench with Markdown, diffs, and SSE streaming
- [`example/ui-ios-todo/`](example/ui-ios-todo/README.md) — iOS/iPadOS Todo app
  sample

See [`example/`](example/README.md) for build notes and status.

## AI-assisted development

The [Joyeer agent skill](skills/README.md) provides language guidance, CLI
workflows, and ownership/error-handling conventions for Copilot, Claude Code,
and Codex.

## Documentation

| Topic | Guide |
|---|---|
| Implemented language surface | [Supported features](docs/impl/supported-features.md) |
| Language reference | [Joyeer specification](specs/README.md) |
| Design philosophy | [Why Joyeer](specs/00-preamble.md) |
| Memory and ownership | [Memory model](specs/04-memory.md) |
| Project manager | [Fern guide](docs/impl/fern.md) |
| Build, install, and troubleshoot | [Building Joyeer](docs/building.md) |
| All documentation | [Documentation index](docs/README.md) |

## Contributing

See [Building Joyeer](docs/building.md) for build and validation commands, and
[AGENTS.md](AGENTS.md) for repository architecture and development conventions.

## License

Licensed under the [Apache License 2.0](LICENSE).