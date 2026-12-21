/* Accessibility: a per-frame semantic tree for assistive technology.
 *
 * CUI draws its own widgets, so a screen reader cannot see them. This header
 * adds a backend-neutral semantic tree: every built-in component records
 * {role, name, state, bounds, test_id} for its widget each frame, and an
 * adapter outside the process (a native AT-SPI bridge, a WASM DOM mirror, a
 * test harness) reads the tree with cui_semantics_snapshot and drives the UI
 * with cui_semantics_perform, which routes through the same handlers as a
 * mouse click or a key press.
 *
 * The core stays dependency-free C99: no D-Bus, no AccessKit, no Rust. The
 * whole feature is behind the CUI_ACCESSIBILITY compile option; with it off,
 * nothing here is compiled and the library is as before.
 *
 * See docs/accessibility.md. */
#ifndef CUI_ACCESSIBILITY_H
#define CUI_ACCESSIBILITY_H

#include "cui.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What a widget is. Adapters map these to their own vocabulary (AT-SPI
 * roles, ARIA roles); CUI never picks a platform. */
typedef enum cui_role {
    CUI_ROLE_NONE = 0,
    CUI_ROLE_GROUP,
    CUI_ROLE_LABEL,
    CUI_ROLE_BUTTON,
    CUI_ROLE_TEXT_BOX,
    CUI_ROLE_CHECKBOX,
    CUI_ROLE_SWITCH,
    CUI_ROLE_SLIDER,
    CUI_ROLE_TAB,
    CUI_ROLE_TAB_PANEL,
    CUI_ROLE_COMBO_BOX,
    CUI_ROLE_LIST_ITEM,
    CUI_ROLE_DIALOG,
    CUI_ROLE_MENU_ITEM,
    CUI_ROLE_SEPARATOR,
    CUI_ROLE_LINK,
    CUI_ROLE_TABLE,
    CUI_ROLE_ROW,
    CUI_ROLE_CELL
} cui_role;

/** State bits of a cui_semantic_node.state field. */
#define CUI_SEM_CHECKED   (1u << 0)
#define CUI_SEM_SELECTED  (1u << 1)
#define CUI_SEM_EXPANDED  (1u << 2)
#define CUI_SEM_ENABLED   (1u << 3)
#define CUI_SEM_FOCUSED   (1u << 4)

/** One widget of the current frame. id is stable across frames (a 64-bit hash
 * of the widget's path and its test_id), so an adapter can keep its own node
 * for it. name, value and test_id point into memory CUI owns or the app
 * passed, valid until the next cui_begin_frame. bounds are x, y, w, h in
 * window points, filled from the frame's layout at cui_end_frame. */
typedef struct cui_semantic_node {
    uint64_t id;
    uint64_t parent;
    cui_role role;
    uint8_t state;
    float bounds[4];
    const char *name;
    const char *value;
    const char *test_id;
} cui_semantic_node;

/** What an adapter asks CUI to do with a node. ACTIVATE is the click, FOCUS
 * takes keyboard focus, SET_VALUE sets a numeric or text value, TEXT_EDIT
 * replaces a text field's contents. They route through the component's own
 * handlers, so a disabled widget rejects them as a disabled click does. */
typedef enum cui_action {
    CUI_ACT_ACTIVATE = 0,
    CUI_ACT_FOCUS,
    CUI_ACT_SET_VALUE,
    CUI_ACT_TEXT_EDIT
} cui_action;

/** The host contract (upstream issue #229): install a provider and CUI calls
 * on_tree with the whole frame's tree at cui_end_frame, after layout, so
 * bounds are final. NULL removes it. A provider also switches on the socket
 * server of cui_accessibility_serve. */
typedef struct cui_accessibility_provider {
    void *user;
    void (*on_tree)(void *user, const cui_semantic_node *nodes, uint32_t count);
} cui_accessibility_provider;

/** Copy of the current frame's tree into out, up to cap nodes; returns how
 * many were written (cap clamped). Call after cui_end_frame. */
CUI_API uint32_t cui_semantics_snapshot(cui_ctx *ui, cui_semantic_node *out, uint32_t cap);

/** Ask CUI to do action to the node id, as if the user had clicked, tabbed
 * or typed it. text and value are used by SET_VALUE and TEXT_EDIT. Returns
 * false when no node has id, or the node is disabled. */
CUI_API bool cui_semantics_perform(cui_ctx *ui, uint64_t node_id, cui_action action, const char *text, double value);

/** Install or remove (NULL) the host provider. */
CUI_API void cui_set_accessibility_provider(cui_ctx *ui, cui_accessibility_provider *p);

/** Give the next recorded node this test_id (for Playwright, dogtail and CI
 * selectors). One shot: consumed by the next record, like a tooltip. */
CUI_API void cui_semantics_test_id(cui_ctx *ui, const char *test_id);

/** Record a node for a widget CUI does not know (a custom paint callback):
 * id is any cui_id you own, role and name say what it is, state the bits
 * above. Bounds come from the frame's layout for id. */
CUI_API void cui_semantics_record(cui_ctx *ui, cui_id id, cui_role role, const char *name, uint8_t state, const char *test_id);

/** Serve the tree over an AF_UNIX socket at socket_path for an out-of-process
 * adapter (tools/cui-atspi-adapter): each frame CUI writes a snapshot frame
 * to every connected adapter and reads action frames back, calling
 * cui_semantics_perform. NULL or "" stops. The path also comes from the
 * CUI_ACCESSIBILITY_SOCKET environment variable when the app does not set
 * one. Adapters never see D-Bus; the app never sees a adapter's protocol. */
CUI_API void cui_accessibility_serve(cui_ctx *ui, const char *socket_path);

#ifdef __cplusplus
}
#endif

#endif /* CUI_ACCESSIBILITY_H */
