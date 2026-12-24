# Accessibility

CUI draws its own widgets, so a screen reader cannot see them by default. The
accessibility layer adds a **semantic tree**: most built-in components record
`{role, name, state, bounds, test_id}` for their widget each frame, and
adapters outside the process read the tree and drive the UI through it.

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
| `role` | `CUI_SEMANTIC_BUTTON`, `CUI_SEMANTIC_TEXT_FIELD`, `CUI_SEMANTIC_CHECKBOX`, ... |
| `state` | `CUI_SEM_CHECKED`, `CUI_SEM_SELECTED`, `CUI_SEM_EXPANDED`, `CUI_SEM_ENABLED`, `CUI_SEM_FOCUSED` |
| `bounds` | x, y, w, h in window points, filled from the frame's layout at `cui_end_frame` |
| `name` | the accessible name: the label, the link text, the field's placeholder |
| `value` | a text field's contents, when it has them |
| `test_id` | an optional selector for Playwright, dogtail and CI |

Built-ins record themselves: buttons, links, checkboxes, switches, radio
buttons, segmented controls, text fields and search fields, tabs, selects
(combo boxes), sliders, dialogs, menu items, list items and separators, and a
marker node per data grid. A widget CUI does not know — a custom paint
callback — records itself with `cui_semantics_record`.

## Reading and driving the tree

```c
cui_semantic_node nodes[256];
uint32_t n = cui_accessibility_tree(ui, nodes, 256);   /* after cui_end_frame */

for (uint32_t i = 0; i < n; i++)
    if (nodes[i].role == CUI_SEMANTIC_BUTTON && !strcmp(nodes[i].name, "Save")) {
        cui_semantic_request req = { nodes[i].id, CUI_SEMANTIC_ACTIVATE, NULL, 0 };
        cui_accessibility_perform(ui, &req);
    }
```

`cui_accessibility_perform` routes through the component's own handlers, so an
activate behaves like the real click — including the disabled check: a
disabled widget rejects it, as a disabled click does. `CUI_SEMANTIC_FOCUS` takes
keyboard focus, `CUI_SEMANTIC_SET_VALUE` and `CUI_SEMANTIC_TEXT_EDIT` set a field's
contents, and `CUI_SEMANTIC_INCREMENT` / `CUI_SEMANTIC_DECREMENT` step a numeric
control. The action is a bitmask (upstream #229), so several may be combined. Queued actions are polled by the component on the next frame, so an
action takes effect one frame after it is sent.

Give the next recorded node a `test_id` with `cui_semantics_test_id` (one
shot, like a tooltip):

```c
cui_semantics_test_id(ui, "save-btn");
cui_button(ui, "Save");
```

## The host provider

A host that wants the tree without a socket installs a provider
(the upstream issue #229 contract). CUI calls `tree` with the whole frame's
tree at `cui_end_frame`, after layout, so bounds are final, and `perform` for
each in-process action request:

```c
static void on_tree(void *user, const cui_semantic_node *nodes, uint32_t count) {
    /* mirror into your own tree: ARIA, AT-SPI, a test harness */
}
static bool on_perform(void *user, const cui_semantic_request *req) {
    /* observe or handle the request yourself */
    return true;
}
cui_set_accessibility_provider(ui, &(cui_accessibility_provider){
    .tree = on_tree, .perform = on_perform });
```

`NULL` removes it.

## The socket server and the AT-SPI adapter

`cui_accessibility_serve(ui, path)` opens an AF_UNIX socket at `path` (or the
`CUI_ACCESSIBILITY_SOCKET` environment variable when the app passes no path).
Each frame CUI writes one SNAP frame to every connected adapter and reads ACT
frames back, calling `cui_accessibility_perform`. `NULL` or `""` stops.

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

## Input method (IME)

A text field that takes non-Latin input needs the host's input method to know
where the caret is and to receive the composition in flight. This is the second
half of upstream issue #229, behind the `CUI_IME` compile option (on by
default). CUI reports the caret rect of the focused text field and the
composition to a host iface; the host maps them to its own text-input protocol
(Wayland `zwp_text_input_v3`, an Android IME, a test harness) and commits text
back. No Wayland or IME types cross the API.

```c
static void on_caret(void *user, const cui_ime_caret *c) { /* place your surface */ }
static void on_comp(void *user, const cui_ime_composition *c) { /* show preedit */ }
cui_set_ime(ui, &(cui_ime_iface){ .caret = on_caret, .composition = on_comp });
```

`cui_ime_set_caret` reports the caret (a new `session` means focus moved to a
different field), and `cui_ime_compose` sends or accepts a composition
(`preedit`, `deletion`, `commit`). Like the accessibility half, with `CUI_IME`
off nothing here is compiled.

## Tests

`tests/test_accessibility.c` is the headless gate: it checks that a known app
emits roles, names, states and bounds, that ids are stable across frames, that
`test_id` lands and is consumed, that actions route through the handlers and
that a disabled widget rejects them, and that the socket round-trip clicks a
button. It runs under `ctest` as `cui_test_accessibility` and needs no
accessibility stack.
