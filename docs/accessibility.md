# Accessibility

CUI draws its own widgets, so a screen reader cannot see them by default. The
accessibility layer adds a **semantic tree**: every built-in component records
`{role, name, state, bounds, test_id}` for its widget each frame, and adapters
outside the process read the tree and drive the UI through it.

The core stays dependency-free C99: no D-Bus, no AccessKit, no Rust linked into
your app. The whole feature is behind one compile option,
`CUI_ACCESSIBILITY` (on by default); with it off, nothing here is compiled and
the library is exactly as before.

```sh
cmake -S . -B build -DCUI_ACCESSIBILITY=ON   # the default
```

## The tree

`cui_semantic_node` is one widget of the current frame:

| field | meaning |
|---|---|
| `id` | stable across frames: a 64-bit hash of the widget's id and its `test_id` |
| `parent` | reserved, 0 in v1 |
| `role` | `CUI_ROLE_BUTTON`, `CUI_ROLE_TEXT_BOX`, `CUI_ROLE_CHECKBOX`, ... |
| `state` | `CUI_SEM_CHECKED`, `CUI_SEM_SELECTED`, `CUI_SEM_EXPANDED`, `CUI_SEM_ENABLED`, `CUI_SEM_FOCUSED` |
| `bounds` | x, y, w, h in window points, filled from the frame's layout at `cui_end_frame` |
| `name` | the accessible name: the label, the link text, the field's placeholder |
| `value` | a text field's contents, when it has them |
| `test_id` | an optional selector for Playwright, dogtail and CI |

Built-ins record themselves: buttons, links, checkboxes and switches, text
fields and search fields, tabs, selects, dialogs, list items and separators.
A widget CUI does not know — a custom paint callback — records itself with
`cui_semantics_record`.

## Reading and driving the tree

```c
cui_semantic_node nodes[256];
uint32_t n = cui_semantics_snapshot(ui, nodes, 256);   /* after cui_end_frame */

for (uint32_t i = 0; i < n; i++)
    if (nodes[i].role == CUI_ROLE_BUTTON && !strcmp(nodes[i].name, "Save"))
        cui_semantics_perform(ui, nodes[i].id, CUI_ACT_ACTIVATE, NULL, 0);
```

`cui_semantics_perform` routes through the component's own handlers, so an
activate behaves like the real click — including the disabled check: a
disabled widget rejects it, as a disabled click does. `CUI_ACT_FOCUS` takes
keyboard focus, `CUI_ACT_SET_VALUE` and `CUI_ACT_TEXT_EDIT` set a field's
contents. Queued actions are polled by the component on the next frame, so an
action takes effect one frame after it is sent.

Give the next recorded node a `test_id` with `cui_semantics_test_id` (one
shot, like a tooltip):

```c
cui_semantics_test_id(ui, "save-btn");
cui_button(ui, "Save");
```

## The host provider

A host that wants the tree without a socket installs a provider
(the upstream issue #229 contract). CUI calls `on_tree` with the whole frame's
tree at `cui_end_frame`, after layout, so bounds are final:

```c
static void on_tree(void *user, const cui_semantic_node *nodes, uint32_t count) {
    /* mirror into your own tree: ARIA, AT-SPI, a test harness */
}
cui_set_accessibility_provider(ui, &(cui_accessibility_provider){ .on_tree = on_tree });
```

`NULL` removes it.

## The socket server and the AT-SPI adapter

`cui_accessibility_serve(ui, path)` opens an AF_UNIX socket at `path` (or the
`CUI_ACCESSIBILITY_SOCKET` environment variable when the app passes no path).
Each frame CUI writes one SNAP frame to every connected adapter and reads ACT
frames back, calling `cui_semantics_perform`. `NULL` or `""` stops.

The wire protocol is small and binary, all integers little-endian
(`src/accessibility/cui_a11y_wire.h`):

```
frame  : u32 magic 'C','U','I','1' | u8 type | u32 payload_len | payload
types  : 1 SNAP (app -> adapter), 2 ACT (adapter -> app)
SNAP   : u32 count, then count nodes:
         u64 id | u64 parent | u32 role | u8 state | 4 x f32 bounds
         u16 name_len | name | u16 value_len | value | u16 test_len | test_id
ACT    : u64 id | u32 action | f64 value | u16 text_len | text
```

`tools/cui-atspi-adapter` is the reference adapter: a separate Rust binary
that connects to the socket, turns each snapshot into an AccessKit tree, and
lets `accesskit_unix` speak AT-SPI, so Orca, dogtail and pyatspi see the app.
Because it is out of process, the app has no D-Bus dependency and the adapter
can be restarted on its own:

```sh
cargo run --manifest-path tools/cui-atspi-adapter/Cargo.toml -- --socket /tmp/cui.sock
```

## WASM

In the browser build the same tree backs a hidden DOM mirror next to the
canvas, so Playwright's `getByRole` and axe-core see real roles and names, and
`window.__cui` gives deterministic dispatch. See [web/README](../web/README.md)
and call `window.__cui.enableSemantics()` to expose the mirror.

## Tests

`tests/test_accessibility.c` is the headless gate: it checks that a known app
emits roles, names, states and bounds, that ids are stable across frames, that
`test_id` lands and is consumed, that actions route through the handlers and
that a disabled widget rejects them, and that the socket round-trip clicks a
button. It runs under `ctest` as `cui_test_accessibility` and needs no
accessibility stack.
