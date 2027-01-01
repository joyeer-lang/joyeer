# Joyeer UI Gallery (`example/ui-gallery`)

A unified, WinUI Gallery–inspired showcase of Joyeer's pure-native GPU UI
framework (`lib/UI/`), replacing the individual M0–M3 desktop milestone demos.

Use the sidebar toggle icon button in the unified window titlebar (next to the
window controls) to collapse or expand the navigation panel. It starts expanded;
hiding it gives the current page the full window width without resetting the
selected page, theme, or input.

## What's Inside

- **Home**: overview cards linking directly to every control and capability.
- **Basic Input**: `Buttons & Badges` (hover transitions, counters, status pills),
  `Checkboxes` (grouped toggles & select-all), and `Text & IME Input`
  (multi-line `TextArea`, `Enter` submit, `Shift+Enter` newline, clipboard
  shortcuts, native CJK IME).
- **Typography & Surfaces**: `Typography & RichText` (font weights, Sans/Mono,
  mixed Latin+CJK wrapping, multi-span `RichText`) and `Surfaces & Shadows`
  (rounded `Quad`s, borders, analytical drop `Shadow`s, live theme presets).
- **FontIcon**: searchable scrollable grid of all 2,557 bundled Lucide 1.96.0
  `.ttf` icons with live size controls and a pinned `GlyphIcon` inspector.
- **Overlays & Dialogs**: in-window `SplitDialog`/`Dialog`/`ToggleSwitch`,
  native OS **System Dialogs** (`UI.pickFolder`, `UI.pickFile`, `UI.pickFiles`,
  `UI.saveFile`, `UI.showMessageDialog`), and anchored `DropdownButton` popovers.
- **Layout & Lists**: interactive `Flexbox Layout` playground (`Row`/`Column`,
  `Justify`, `Gap`, `FlexGrow`) and `ScrollView & Todo` (keyed scrolling,
  `@collect` inline `for`/`if`/`match`).
- **Async & Architecture**: `Async File Viewer` (`spawn` + `System.readFileUtf8`
  + `UI.TaskReply`) and `Streaming & Composition` (`UI.StreamSender` live token
  streaming + `UI.mapAction` sub-component lifting).

## Build & Run

```bash
fern build --manifest-path example/ui-gallery/project.toml
fern run --manifest-path example/ui-gallery/project.toml
```

Run the headless smoke test:

```bash
fern run --manifest-path example/ui-gallery/project.toml -- --smoke-test
```
