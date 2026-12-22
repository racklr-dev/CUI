# AT-SPI functional testing: bootstrap runbook

Everything needed to run, extend, and debug the out-of-process AT-SPI
functional test for a native CUI app (hyperjay), and a record of every
change made to get it green. Read this first if you are picking the work
up cold.

## What this is

CUI apps publish a *semantic tree* (one flat list of nodes: id, parent,
role, state, bounds, name, value, test_id) over a unix socket. The
`cui-atspi-adapter` (Rust, AccessKit + accesskit_unix) reads that socket,
builds an AT-SPI tree, and registers it on the a11y D-Bus. A pyatspi
driver then finds/invokes/reads accessibles, and `jolt-ui-test` drives a
manifest of cases against it.

Pipeline:

    CUI app --(unix socket, SNAP frames)--> cui-atspi-adapter --(AT-SPI D-Bus)--> pyatspi driver --(rpc)--> jolt-ui-test runner

## The five moving parts

1. **CUI serve side** (`src/accessibility/cui_accessibility.c`)
   - `cui_accessibility_serve(ui, path)` binds the socket. It is called
     from `cui__plat_init` so any app that sets `CUI_ACCESSIBILITY_SOCKET`
     gets a server for free.
   - Per frame: `cui__sem_begin_frame` (cui_core.c) resets the node list,
     widgets call `cui__sem_record`, `cui__sem_end_frame` fills bounds and
     sends one SNAP frame to every connected client.
   - `cui__sem_record` is the only way a widget enters the tree. A widget
     that does not call it is invisible to AT-SPI.

2. **glimmer-cui pump** (`src/glimmer_cui/core.clj`, `run-app`)
   - The app loop only frames on X events, so an idle app never runs
     `cui__sem_end_frame` and never sends a SNAP (this was the empty-tree
     bug). When `CUI_ACCESSIBILITY_SOCKET` is set, `run-app` now requests a
     0.05s wakeup every loop so the tree keeps flowing.

3. **cui-atspi-adapter** (`tools/cui-atspi-adapter`, Rust)
   - `lib.rs parse_snap` decodes frames; `build_update` maps roles to
     AccessKit and wires a synthetic root (CUI sends a flat list, parent==0).
   - Buttons (role 3) and links (role 15) get an AccessKit Click action.
   - `main.rs` takes the socket path as a positional arg (NOT `--socket`).

4. **pyatspi driver** (`jolt-ui-test/drivers/atspi_driver.py`, wrapped by
   `atspi_driver.sh`)
   - Verbs: `:find {:role :name :test-id}`, `:invoke {:handle :action
   :text}`, `:read {:handle :what}`, `:visible {:target}` (or flat fields).
   - `:visible` returns `{:visible bool}`; it unwraps `:target` if present.
   - `:test-id` matching is effectively dead: AccessKit has no custom
     attribute API, so targets must use `:role`/`:name`.

5. **jolt-ui-test runner**
   - `cli.clj` builds a per-case adapter from each case's `:surface`
     (it used to use the first case's surface for everything).
   - `adapters/atspi/adapter.clj`: `:click` settles 300ms after invoke;
     `:visible` read polls find for ~1s before giving up.

## Running it (hyperjay example)

```sh
# 1. X server + a11y bus
Xvfb :90 -screen 0 1280x800x24 &
export DISPLAY=:90
export AT_SPI_BUS=unix:path=/run/user/1000/at-spi/bus
export DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/atspi-bus

# 2. the app, with the a11y socket on
export CUI_ACCESSIBILITY_SOCKET=/tmp/cui.sock
cd hyperjay && jolt -m hyperjay.wire-frames.main &

# 3. the adapter (positional socket path)
cui-atspi-adapter/target/release/cui-atspi-adapter /tmp/cui.sock &

# 4. the run
cd jolt-ui-test
jolt -m ui_test.cli run --manifest hyperjay/spec/hyperjay_manifest.edn
```

Green as of this writing (run 574031570): all 5 cases pass —
home-empty, wasm-home-semantic, create-vm-wizard, atspi-create-vm,
atspi-native-buttons.

## Every change made, by repo

### CUI
- `cui_accessibility_serve` wired into `cui__plat_init` (auto-serve when
  `CUI_ACCESSIBILITY_SOCKET` is set).
- `cui_confirm_opts` gained `:disabled`; `cui_confirm_button_ex` ORs it with
  `cui_is_disabled` and now records a `CUI_SEMANTIC_BUTTON` node (the
  wizard's Create button was invisible without this).
- `cui_text_opts` gained `:weight` (opts drift from glimmer-cui).
- `cui_nav_item_ex` records a `CUI_SEMANTIC_LINK` node (nav bar was
  unreachable over AT-SPI).
- gitlibs `cui/impl.clj encode-struct!` guard: a keyword in a numeric
  `:scalar` field now throws `"<struct> field <k> expects a number, got
  keyword <v>"` instead of a bare ClassCastException.

### glimmer-cui
- `run-app` pumps a 0.05s wakeup when `CUI_ACCESSIBILITY_SOCKET` is set.

### jolt-ui-test
- driver: `:visible` verb; atspi adapter: `:visible` poll + `:click` settle;
  `cli.clj` per-case `:surface` dispatch.

### hyperjay
- `spec/hyperjay_manifest.edn`: `atspi-create-vm` and `atspi-native-buttons`
  cases, targeted by `:role`/`:name` (not test-id).

## Gotchas that cost time

- Idle app sends no SNAP -> empty tree. The pump fixes it.
- Adapter socket is a positional arg, not `--socket`.
- A widget with no `cui__sem_record` call is invisible; nav-item and
  confirm-button both needed one.
- Cases share one app instance: a navigating case leaks state into the next.
  Order matters (atspi-create-vm before atspi-native-buttons); a per-case
  reset hook is the real fix.
- The wizard/settings keyword->Number crash was a stale-state artifact; it
  does not reproduce on a clean run, and the impl.clj guard names it if it
  returns.
- Rebuild after header edits: cmake the gitlibs build, copy `libcui.so`,
  and regenerate bindings with `python gen/gen.py <CUI>` (pycparser lives in
  /tmp/pycenv).
