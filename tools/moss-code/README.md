# Moss Code — Agent Harness & JVM Decompiler Workbench

Pure-native GPU-rendered AI Agent Harness and JVM decompiler workbench written in Joyeer, linking the in-process [Moss](../moss/README.md) JVM analysis engine (`moss.jvm`, `moss.archive`, `moss.analysis`, `moss.output`, `moss.cli`) directly with `lib/UI`, `lib/Http`, and a modular multi-round agent harness (`src/harness*.joyeer` + `shell_hal/`).

## Capabilities

- **General-purpose Agent Harness** (comparable to GitHub Copilot, Claude Code, and Antigravity):
  - **Modular Tool Registry** (`src/harness_types.joyeer`, `src/harness.joyeer`): dynamically registers built-in workspace tools, Moss JVM decompiler tools, and external HTTP MCP server tools, serializing schemas for both `/v1/chat/completions` and `/responses` wire adapters.
  - **Workspace File & Search Tools** (`src/harness_tools_fs.joyeer`): `read_file` (1-based line ranges + line numbers), `edit_file` (exact unique replacement with atomic writes and inline `DiffCard` rendering), `create_file`, `delete_file`, `list_dir`, `glob` (recursive `*`/`?`/`**` matching with ignore defaults), and `grep` (bounded text search with glob filter and context lines).
  - **Shell Execution, Planning, Web & External MCP Client** (`src/harness_tools_exec.joyeer`, `shell_hal/shell.joyeer`): `run_command` (thread-safe captured stdout/stderr + exit code + timeout + output cap over `posix_spawn`/`CreateProcessW`), `todo_write` / `todo_read` session task checklists, `web_fetch`, and HTTP MCP client (`tools/list` + `tools/call`).
  - **Autonomous Multi-Round Loop & Safety Controls**: configurable turn budget (up to 64 rounds), automatic context compaction for long tool runs, consecutive-error guardrails, workspace path boundary checks, and three execution permission modes (**Read-Only**, **Safe Auto**, **Full Auto**) selectable in the composer, Settings, CLI (`--mode`), or `/mode`.
  - **Slash Commands**: `/tools`, `/todos`, `/mode <read-only|safe-auto|full-auto>`, `/decompile`, `/cfg`, `/rename`, `/models`, `/clear`, `/help`.
- **Copilot-style grouped sessions**: organize conversations under standalone **Chats** and collapsible **Project / Folder** groups (persisted in `config.json`), with sidebar search/type filtering (`All`, `Chats`, `Projects`) and per-session workspace/binary target context.
- **In-process Moss JVM & archive browsing**: opens `.jar`, `.apk`, `.zip`, and `.class` files in the right **Files** tab (showing directory/class/dex/xml/meta structure and per-class methods), and renders exact `javap -c -p -l` bytecode, structural `CFG` (dominators & loops), and AI-reconstructed Java in **Canvas**.
- **Configurable AI providers**:
  - **Ollama (Local)**: OpenAI-compatible `/v1/chat/completions` streaming with `/api/tags` local model discovery, full harness tool-calling loop, and automatic fallback for local models without native function calling.
  - **GitHub Copilot (Subscription)**: built-in GitHub OAuth Device Flow (`Sign in with GitHub` with automatic code copy & browser launch), local token auto-detection (`COPILOT_GITHUB_TOKEN` / `GITHUB_COPILOT_TOKEN` or `github-copilot/apps.json` / `hosts.json`), automatic `copilot_internal/v2/token` session exchange & expiry/401 refresh, live `/models` discovery, `/chat/completions` + `/responses` routing, and streaming harness tool-calling.
  - **Demo (Offline)**: zero-network preview powered by in-process Moss disassembly.
- **MCP Server (JSON-RPC 2.0)** for Claude Code, Cursor, Codex, and other MCP clients:
  - **Stdio mode**: `moss-code --mcp [--target <path>] [--read-only]`
  - **Live HTTP bridge**: toggleable `http://127.0.0.1:9741/mcp` server inside the running desktop app that syncs external `moss_propose_rename` overlay entries directly into the GPU UI.

## Build and run

With `JOYEER_BUILD_UI=ON` and `JOYEER_BUILD_COMPRESSION=ON`:

```text
out/build/<preset>/bin/fern build --compiler out/build/<preset>/bin/joyeer --manifest-path tools/moss-code/project.toml --bin-dir out/build/<preset>/moss-code-bin
out/build/<preset>/moss-code-bin/moss-code --smoke-test
out/build/<preset>/moss-code-bin/moss-code --cwd <workspace-dir> --mode safe-auto
out/build/<preset>/moss-code-bin/moss-code --target tools/moss/tests/fixtures/jvm/Fixtures.jar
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
