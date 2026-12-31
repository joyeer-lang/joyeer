# Moss Code — JVM Decompiler & AI Workbench (MVP)

Pure-native GPU-rendered desktop decompiler and MCP server written in Joyeer, linking the in-process [Moss](../../tools/moss/README.md) JVM analysis engine (`moss.jvm`, `moss.archive`, `moss.analysis`, `moss.output`, `moss.cli`) directly with `lib/UI` and `lib/Http`.

## Capabilities

- **Copilot-style grouped sessions**: organize conversations under standalone **Chats** and collapsible **Project / Folder** groups (persisted in `config.json`), with sidebar search/type filtering (`All`, `Chats`, `Projects`) and per-session binary target context.
- **In-process Moss JVM & archive browsing**: opens `.jar`, `.apk`, `.zip`, and `.class` files in the right **Files** tab (showing directory/class/dex/xml/meta structure and per-class methods), and renders exact `javap -c -p -l` bytecode, structural `CFG` (dominators & loops), and AI-reconstructed Java in **Canvas**.
- **Configurable AI providers**:
  - **Ollama (Local)**: OpenAI-compatible `/v1/chat/completions` streaming with `/api/tags` local model discovery, Moss tool-calling loop, and automatic fallback to pinned Bytecode + CFG context for local models without native function calling.
  - **GitHub Copilot (Subscription)**: built-in GitHub OAuth Device Flow (`Sign in with GitHub` with automatic code copy & browser launch), local token auto-detection (`COPILOT_GITHUB_TOKEN` / `GITHUB_COPILOT_TOKEN` or `github-copilot/apps.json` / `hosts.json`), automatic `copilot_internal/v2/token` session exchange & expiry/401 refresh, live `/models` discovery, masked token UI, GitHub Enterprise host configuration, and streaming tool-calling chat.
  - **Demo (Offline)**: zero-network preview powered by in-process Moss disassembly.
- **MCP Server (JSON-RPC 2.0)** for Claude Code, Cursor, Codex, and other MCP clients:
  - **Stdio mode**: `moss-code --mcp [--target <path>] [--read-only]`
  - **Live HTTP bridge**: toggleable `http://127.0.0.1:9741/mcp` server inside the running desktop app that syncs external `moss_propose_rename` overlay entries directly into the GPU UI.

## Build and run

From an MSVC Developer shell matching your target architecture (with `JOYEER_BUILD_UI=ON` and `JOYEER_BUILD_COMPRESSION=ON`):

```text
out/build/arm64-debug/bin/fern build --compiler out/build/arm64-debug/bin/joyeer --manifest-path example/moss-code/project.toml --bin-dir target/bin
target/bin/moss-code --smoke-test
target/bin/moss-code --target tools/moss/tests/fixtures/jvm/Fixtures.jar
```

## Connect Claude Code via MCP

### Stdio (headless)

```json
{
  "mcpServers": {
    "moss-code": {
      "command": "<path-to>/moss-code",
      "args": ["--mcp"]
    }
  }
}
```

### Live Desktop Bridge (HTTP)

Click **Start Live MCP** in the sidebar (or in **Settings**) and connect to `http://127.0.0.1:9741/mcp`.
