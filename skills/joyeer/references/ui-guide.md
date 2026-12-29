# Joyeer UI guide (`import UI`)

`UI` is an optional staged standard module (paired with `UI.PlatformHAL`) for
building native GPU-accelerated applications in pure Joyeer with deterministic
destruction, 0% idle CPU event waiting, Flexbox layout, GPU glyph-atlas text
rendering, IME/clipboard support, custom TTF/OTF fonts, and built-in Lucide
icons.

## Supported platforms

- **Windows:** Win32 windowing + Direct3D 11 (`sokol_gfx`) + DirectWrite text.
- **macOS:** AppKit windowing + Metal (`sokol_gfx`) + CoreText text.
- **iOS / iPadOS:** UIKit host-driven `AppDriver` + Metal + CoreText (cross-compiled
  with `joyeer --target arm64-apple-ios17.0[-simulator] --emit-object ...`).

## Project setup (`fern`)

Add `"UI"` to `dependencies` in `project.toml` (the staged native UI archive is
linked automatically only when `UI` is imported):

```toml
schema-version = 1

[module]
name = "hello.ui"
kind = "bin"
output = "hello-ui"
sources = ["src/main.joyeer"]
dependencies = ["UI", "Foundation", "System"]
```

## Minimal TEA application (`runApp`)

Joyeer UI uses The Elm Architecture (TEA): immutable `view(state)` returns a
declarative `Element<Action>` tree using trailing `@collect` blocks;
`update(state:action:tasks:)` mutates state and optionally schedules background
tasks or returns a `Command<Action>`.

```joyeer
import UI

struct AppState {
    var count: Int = 0
}

enum AppAction {
    Increment,
    Reset,
}

func update(
    state: inout AppState,
    action: AppAction,
    tasks: inout AppTasks<AppAction>): Command<AppAction> {
    let _tasks = tasks.activeCount()
    match action {
        .Increment => { &state.count += 1 },
        .Reset => { &state.count = 0 },
    }
    return commandNone()
}

func view(state: AppState): Element<AppAction> {
    return VStack(gap: 16.0, styles: [.Padding(24.0), .Width(.Percent(100.0)), .Height(.Percent(100.0))]) {
        Text(value: "Count: \(state.count)", styles: [.FontSize(24.0), .FontWeight(.Bold)])
        HStack(gap: 10.0) {
            Button(label: "Add 1", onClick: .Increment)
            Button(label: "Reset", onClick: .Reset)
        }
    }
}

func main(args: [String]): Int {
    let _args = args
    match runApp(
        options: AppOptions(title: "Counter", width: 480, height: 300),
        initialState: AppState(),
        update: update,
        view: view) {
        .Ok(()) => return 0,
        .Err(_) => return 1,
    }
}
```

### `AppOptions` fields (all except `title` have defaults)

```joyeer
public struct AppOptions {
    public let title: String
    public let width: Int32 = 960
    public let height: Int32 = 640
    public let resizable: Bool = true
    public let hidden: Bool = false
    public let softwareAdapter: Bool = false
    public let customTitlebar: Bool = false
    public let fonts: [FontAsset] = []
    public let clearColor: Color = colorRgb8(r: 15, g: 19, b: 28)
    public let closeOnEscape: Bool = true
    public let respectSafeArea: Bool = true
}
```

### `Command<A>` helpers

- `commandNone()` / `.None`
- `commandEmit(action: a)` / `.Emit(a)` — enqueue a follow-up action
- `commandBatch(commands: [...])` / `.Batch([...])`

For mobile or custom host loops, `createAppDriver(...)` returns a steppable
`AppDriver<S, A>` with `isRunning()`, `&driver.step(nowNs:)`,
`driver.waitEvents()`, and `consume driver.shutdown()`.

---

## Core elements (`Element<A>`)

Every container builder accepts a trailing `@collect` block of child elements.
Pass stable `key: "id"` strings on dynamic siblings, `ScrollView`, and
`TextArea` nodes so the retained arena preserves scroll offsets, carets, IME
preedit, and hover transitions across frames.

| Builder | Purpose / key parameters |
|---|---|
| `View(styles:key:onClick:) { ... }` | Generic styled Flexbox box (default column); optional `onClick: A?` |
| `VStack(gap:styles:key:) { ... }` | Vertical stack (`.FlexDirection(.Column)`, `.Gap(gap)`) |
| `HStack(gap:styles:key:) { ... }` | Horizontal stack (`.FlexDirection(.Row)`, `.Gap(gap)`) |
| `Card(gap:styles:key:) { ... }` | Elevated rounded surface with default padding and border |
| `ScrollView(styles:key:) { ... }` | Clipped vertically scrollable container with retained scroll offset |
| `Text(value:styles:selectable:key:)` | Single-line (or wrapped with `.Wrap(true)`) text leaf |
| `Paragraph(value:styles:selectable:key:)` | Wrapped multi-line text, selectable by default (`selectable: true`) |
| `RichText(spans:styles:key:)` | Multi-span styled wrapped text using `[TextSpan]` (`textSpan(text:color:fontWeight:fontFamily:background:)`) |
| `TextArea(value:placeholder:onChange:onSubmit:styles:key:)` | Multi-line editable text input with caret, selection, clipboard, and native IME (`onChange: ((String): A)?`, `onSubmit: A?`) |
| `Button(label:onClick:styles:key:)` | Interactive button with hover transition |
| `Checkbox(label:checked:onToggle:styles:key:)` | Interactive checkbox with hover transition |
| `Badge(label:background:color:)` | Rounded pill status badge |
| `Spacer()` | Flexible `.FlexGrow(1.0)` spacer |
| `Divider(color:height:)` | Full-width horizontal hairline |
| `VerticalDivider(color:width:)` | Full-height vertical hairline |
| `ResizeHandle(onDrag:onReset:color:hoverColor:width:fromEnd:key:)` | Draggable vertical pane splitter with expanded hit zone, resize cursor, hover highlight, and double-click `onReset: A?`. Set `fromEnd: true` for right-anchored panes (receives width from the right window edge) |
| `SidebarToggleButton(expanded:onClick:iconColor:hoverBackground:key:)` | Titlebar left-sidebar toggle icon button (uses built-in Lucide `PanelLeft`) |
| `InspectorToggleButton(expanded:onClick:iconColor:hoverBackground:key:)` | Titlebar right-inspector toggle icon button (uses built-in Lucide `PanelRight`) |
| `Icon(name:size:color:styles:key:)` | Built-in Lucide icon (`LucideIcon`) |
| `GlyphIcon(fontFamily:codepoint:size:color:styles:key:)` | Glyph from any loaded custom icon `.ttf`/`.otf` font |
| `mapAction(element:transform:)` | Map `Element<A>` to `Element<B>` for modular sub-components |

> **Action type requirement:** `A` must conform to `Copyable` (ordinary structs
> and enums without `deinit` are `Copyable`).

---

## Styles, colors, and Flexbox

Pass styles as `[Style]`. Later entries override earlier ones.

### `Style` variants

- **Sizing:** `.Width(Length)`, `.Height(Length)`, `.MinWidth(Length)`,
  `.MinHeight(Length)`, `.MaxWidth(Length)`, `.MaxHeight(Length)` where
  `Length` is `.Auto`, `.Px(Float)`, or `.Percent(Float)`.
- **Spacing:** `.Padding(Float)`, `.PaddingXY(horizontal: Float, vertical: Float)`,
  `.PaddingEdges(Edges)`, `.Margin(Float)`, `.MarginEdges(Edges)`, `.Gap(Float)`.
- **Flexbox & positioning:** `.FlexDirection(.Row | .Column)`, `.FlexGrow(Float)`,
  `.FlexShrink(Float)`, `.FlexBasis(Length)`, `.Position(.Relative | .Absolute)`,
  `.Inset(Inset(top:right:bottom:left:))`,
  `.Justify(.Start | .Center | .End | .SpaceBetween | .SpaceAround)`,
  `.Align(.Stretch | .Start | .Center | .End)`,
  `.AlignSelf(.Auto | .Stretch | .Start | .Center | .End)`.
- **Typography:** `.Color(Color)`, `.FontSize(Float)`,
  `.FontWeight(.Regular | .Medium | .SemiBold | .Bold)`,
  `.FontFamily(.Sans | .Mono | .Custom(String))`, `.LineHeight(Float)`,
  `.Wrap(Bool)`.
- **Surfaces & motion:** `.Background(Color)`, `.CornerRadius(Float)`,
  `.CornerRadii(Corners)`, `.Border(width: Float, color: Color)`,
  `.Shadow(blur: Float, offsetY: Float, color: Color)`,
  `.Hover([Style])`, `.Transition(ms: Int)`, `.Group([Style])`.

### Color and geometry helpers

```joyeer
colorRgb(r: Float, g: Float, b: Float): Color
colorRgba(r: Float, g: Float, b: Float, a: Float): Color
colorRgb8(r: UInt8, g: UInt8, b: UInt8): Color
colorRgba8(r: UInt8, g: UInt8, b: UInt8, a: UInt8): Color
colorTransparent(): Color

Edges(top: Float, right: Float, bottom: Float, left: Float)
uniformEdges(width: Float): Edges
zeroEdges(): Edges
uniformCorners(radius: Float): Corners
zeroCorners(): Corners
```

---

## Custom fonts and Lucide icons

Load custom `.ttf` / `.otf` fonts declaratively in `AppOptions.fonts` and
reference them with `.FontFamily(.Custom("my-family"))`:

```joyeer
let options = AppOptions(
    title: "Custom Font Demo",
    fonts: [
        fontFromFile(family: "Inter", path: "assets/Inter-Regular.ttf", weight: fontWeightRegular),
        fontFromFile(family: "Inter", path: "assets/Inter-Bold.ttf", weight: fontWeightBold),
        // Or embed bytes: fontFromBytes(family: "Icons", bytes: myBytes)
    ])
```

The built-in Lucide icon font (`builtinLucideFamily` = `"lucide"`) is available
out of the box for `Icon(name:size:color:)`:

```joyeer
Icon(name: .Search, size: 16.0, color: colorRgb8(r: 148, g: 163, b: 184))
```

Available `LucideIcon` cases include `.PanelLeft`, `.PanelLeftClose`,
`.PanelLeftOpen`, `.PanelRight`, `.PanelRightClose`, `.PanelRightOpen`,
`.Search`, `.Plus`, `.Minus`, `.ChevronLeft`, `.ChevronRight`,
`.ChevronDown`, `.ChevronUp`, `.Terminal`, `.GitBranch`, `.FileCode`,
`.FileText`, `.Folder`, `.Check`, `.X`, `.Copy`, `.Send`, `.Sparkles`,
`.Settings`, `.Trash2`, `.RefreshCw`, `.Sun`, `.Moon`, `.Play`, `.Square`,
`.SlidersHorizontal`, `.Layers`, `.LayoutGrid`, `.Type`, `.Palette`,
`.ListTodo`, `.Radio`, `.Home`, `.ArrowLeft`, `.ArrowRight`, `.Menu`, `.Code`,
`.Diff`, `.MessageSquare`.

---

## Unified custom titlebar and multi-pane chrome

Set `customTitlebar: true` in `AppOptions` to extend content into the window
titlebar (for unified sidebar/header chrome). Query `defaultTitlebarInsets()`
(`TitlebarInsets { height, left, right }`) to leave room for macOS traffic
lights (`left`) or native Windows caption buttons (`right`, which handle
minimize/maximize/close automatically). Place `SidebarToggleButton(...)` on
the left edge, `InspectorToggleButton(...)` on the right edge, and
`ResizeHandle(...)` between adjacent panes (`fromEnd: false` for left sidebar,
`fromEnd: true` for right inspector).

Overflowing `ScrollView` nodes with `.FlexGrow(1.0)` automatically apply
`min-height: 0` semantics so they scroll internally without shrinking sibling
toolbars or docks.

For headless layout/interaction tests, use `reconcileFull(tree:root:actions:changeHandlers:dragHandlers:)`
with `layoutRetainedTreeHeadless(tree:availableWidth:availableHeight:)` and
`hitTest(tree:x:y:)`.

---

## Background tasks and streaming (`AppTasks<A>`)

Never perform blocking file I/O or network calls inside `update` or `view`.
Spawn a background task with `AppTasks<A>` so the UI thread stays responsive
and wakes immediately when results arrive (and every `JoinHandle` is joined
automatically on completion or shutdown).

### One-shot task (`TaskReply<A>`)

```joyeer
struct LoadJob {
    let path: String
    var reply: TaskReply<AppAction>
}

func loadWorker(job: consuming LoadJob): Void {
    // Perform System / Http work here, then deliver one action:
    let _sent = consume job.reply.send(action: .Loaded("done"))
}

// Inside update(state: inout AppState, action: AppAction, tasks: inout AppTasks<AppAction>):
var rx: ChannelReceiver<AppAction>
var reply: TaskReply<AppAction>
let taskId = openTaskReply(tasks: &tasks, receiver: &rx, reply: &reply)
let handle = spawn(
    function: loadWorker,
    input: LoadJob(path: path, reply: consume reply))
&tasks.track(taskId: taskId, receiver: consume rx, handle: consume handle)
```

### Multi-message streaming task (`StreamSender<A>`, e.g. HTTP/SSE)

```joyeer
func streamWorker(stream: consuming StreamSender<AppAction>): Void {
    let _ok = stream.emit(action: .Chunk("hello "))
    let _ok2 = stream.emit(action: .Chunk("world"))
    consume stream.finish()
}

// Inside update:
var rx: ChannelReceiver<AppAction?>
var stream: StreamSender<AppAction>
let taskId = openTaskStream(tasks: &tasks, capacity: 32, receiver: &rx, stream: &stream)
let handle = spawn(function: streamWorker, input: consume stream)
&tasks.trackStream(taskId: taskId, receiver: consume rx, handle: consume handle)
```

> **Important:** Remember Joyeer's concurrency rule: a program that calls
> `spawn` cannot call `System.runProcess` or `System.startProcess`.

## Clipboard and memoization

- Clipboard helpers: `clipboardRead(): Result<String, WindowError>` and
  `clipboardWrite(text: String): Result<Void, WindowError>`.
- Subtree caching: `MemoCache<K: Equatable & Copyable, A: Copyable>` via
  `newMemoCache()` and `memo(...)` avoids rebuilding unchanged subtrees.
