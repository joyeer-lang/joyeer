# Examples

Larger Joyeer programs than the single-file samples in
[`skills/joyeer/examples/`](../skills/joyeer/examples/README.md). Each example
is its own fern project with a `project.toml`, and none is a member of the root
workspace, so building the compiler and running CTest never depends on them.

| Example | What it shows | Status |
|---|---|---|
| [`web-server/`](web-server/README.md) | A web server that serves a directory of Markdown files, with a pool of worker tasks fed through channels | Uses the provisional [TCP API](../specs/18-host.md#186-tcp-networking); verified on Windows and Linux, with macOS validation pending |
| [`ui-gallery/`](ui-gallery/README.md) | Unified WinUI Gallery–style showcase of `lib/UI/` (Buttons & Badges, Checkboxes, multi-line `TextArea` & IME, Typography & `RichText`, GPU Surfaces & Shadows, Flexbox playground, `ScrollView` & Todo list, async `spawn` File Viewer, and `StreamSender` + `UI.mapAction`) | Optional (`-DJOYEER_BUILD_UI=ON`); macOS ARM64 verified |
| [`ui-ios-todo/`](ui-ios-todo/README.md) | iOS & iPadOS Todo app bundle sample running on UIKit + Metal + CoreText | Optional (`-DJOYEER_BUILD_UI=ON`); iOS Simulator / Device |

The macOS Remote Desktop (RDP) server has moved to its own repository:
[`joyeer-lang/joyeer-remote-desktop`](https://github.com/joyeer-lang/joyeer-remote-desktop).

Moss Code (the native GPU-rendered JVM decompiler and AI workbench) has moved
to [`tools/moss-code/`](../tools/moss-code/README.md).
