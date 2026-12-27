/* Accessibility: a per-frame semantic tree for assistive technology.
 *
 * CUI draws its own widgets, so a screen reader cannot see them. This header
 * adds a backend-neutral semantic tree: most built-in components record
 * {role, name, state, bounds, test_id} for their widget each frame, and an
 * adapter outside the process (a native AT-SPI bridge, a WASM DOM mirror, a
 * test harness) reads the tree with cui_accessibility_tree and drives the UI
 * with cui_accessibility_perform, which routes through the same handlers as a
 * mouse click or a key press.
 *
 * The public contract follows upstream issue #229 (yappologistic/CUI#229):
 * an opt-in host accessibility provider installed with
 * cui_set_accessibility_provider, a tree pull (cui_accessibility_tree) and an
 * action entry point (cui_accessibility_perform) taking a cui_semantic_request.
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

/** What a widget is (upstream #229: cui_semantic_role). Adapters map these to
 * their own vocabulary (AT-SPI roles, ARIA roles); CUI never picks a platform.
 * The first eighteen values are CUI's widget set and their numeric values are
 * part of the adapter wire format, so they never shift; WINDOW/TEXT/LIST are
 * #229's additions, and RADIO/SEGMENTED are appended behind those. */
typedef enum cui_semantic_role {
    CUI_SEMANTIC_NONE = 0,
    CUI_SEMANTIC_GROUP = 1,
    CUI_SEMANTIC_LABEL = 2,
    CUI_SEMANTIC_BUTTON = 3,
    CUI_SEMANTIC_TEXT_FIELD = 4,   /* #229's CUI_SEMANTIC_TEXT_FIELD */
    CUI_SEMANTIC_CHECKBOX = 5,
    CUI_SEMANTIC_SWITCH = 6,
    CUI_SEMANTIC_SLIDER = 7,
    CUI_SEMANTIC_TAB = 8,
    CUI_SEMANTIC_TAB_PANEL = 9,
    CUI_SEMANTIC_COMBO_BOX = 10,
    CUI_SEMANTIC_LIST_ITEM = 11,
    CUI_SEMANTIC_DIALOG = 12,
    CUI_SEMANTIC_MENU_ITEM = 13,
    CUI_SEMANTIC_SEPARATOR = 14,
    CUI_SEMANTIC_LINK = 15,
    CUI_SEMANTIC_TABLE = 16,
    CUI_SEMANTIC_ROW = 17,
    CUI_SEMANTIC_CELL = 18,
    CUI_SEMANTIC_WINDOW = 19,      /* #229 additions */
    CUI_SEMANTIC_TEXT = 20,
    CUI_SEMANTIC_LIST = 21,
    CUI_SEMANTIC_RADIO = 22,       /* appended: a radio button (toggle row kind 2) */
    CUI_SEMANTIC_SEGMENTED = 23    /* appended: a segmented control (segments kind 0) */
} cui_semantic_role;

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
    cui_semantic_role role;
    uint8_t state;
    float bounds[4];
    const char *name;
    const char *value;
    const char *test_id;
} cui_semantic_node;

/** What an adapter asks CUI to do with a node (upstream #229: a bitmask, so
 * several may be combined). ACTIVATE is the click, FOCUS takes keyboard focus,
 * INCREMENT/DECREMENT step a numeric control, SET_VALUE sets a numeric or text
 * value, TEXT_EDIT replaces a text field's contents. They route through the
 * component's own handlers, so a disabled widget rejects them as a disabled
 * click does. */
typedef enum cui_semantic_action {
    CUI_SEMANTIC_FOCUS     = 1 << 0,
    CUI_SEMANTIC_ACTIVATE  = 1 << 1,
    CUI_SEMANTIC_INCREMENT = 1 << 2,
    CUI_SEMANTIC_DECREMENT = 1 << 3,
    CUI_SEMANTIC_SET_VALUE = 1 << 4,
    CUI_SEMANTIC_TEXT_EDIT = 1 << 5   /* CUI extension: replace text contents */
} cui_semantic_action;

/** One action request: the node to act on, what to do, and the payload for
 * SET_VALUE / TEXT_EDIT (upstream #229: cui_semantic_request). */
typedef struct cui_semantic_request {
    uint64_t id;
    cui_semantic_action action;
    const char *text;
    double value;
} cui_semantic_request;

/** The host contract (upstream issue #229): install a provider and CUI calls
 * tree with the whole frame's tree at cui_end_frame, after layout, so bounds
 * are final, and perform for in-process action requests. NULL removes it. A
 * provider also switches on the socket server of cui_accessibility_serve. */
typedef struct cui_accessibility_provider {
    void *user;
    void (*tree)(void *user, const cui_semantic_node *nodes, uint32_t count);
    bool (*perform)(void *user, const cui_semantic_request *request);
} cui_accessibility_provider;

/** Copy of the current frame's tree into out, up to cap nodes; returns how
 * many were written (cap clamped). Call after cui_end_frame. (#229's
 * cui_accessibility_tree.) */
CUI_API uint32_t cui_accessibility_tree(cui_ctx *ui, cui_semantic_node *out, uint32_t cap);

/** Ask CUI to do request's action to node id, as if the user had clicked,
 * tabbed or typed it. Returns false when no node has id, or the node is
 * disabled. (#229's cui_accessibility_perform.) */
CUI_API bool cui_accessibility_perform(cui_ctx *ui, const cui_semantic_request *request);

/** Install or remove (NULL) the host provider. */
CUI_API void cui_set_accessibility_provider(cui_ctx *ui, const cui_accessibility_provider *provider);

/** Give the next recorded node this test_id (for Playwright, dogtail and CI
 * selectors). One shot: consumed by the next record, like a tooltip. */
CUI_API void cui_semantics_test_id(cui_ctx *ui, const char *test_id);

/** Record a node for a widget CUI does not know (a custom paint callback):
 * id is any cui_id you own, role and name say what it is, state the bits
 * above. Bounds come from the frame's layout for id. */
CUI_API void cui_semantics_record(cui_ctx *ui, cui_id id, cui_semantic_role role, const char *name, uint8_t state, const char *test_id);

/** Serve the tree over an AF_UNIX socket at socket_path for an out-of-process
 * adapter (tools/cui-atspi-adapter): each frame CUI writes a snapshot frame
 * to every connected adapter and reads action frames back, calling
 * cui_accessibility_perform. NULL or "" stops service and returns; it does not
 * fall back to the environment. To start from the CUI_ACCESSIBILITY_SOCKET
 * environment variable when the app sets none, call
 * cui_accessibility_serve_from_env. Adapters never see D-Bus; the app never
 * sees a adapter's protocol. */
CUI_API void cui_accessibility_serve(cui_ctx *ui, const char *socket_path);

/** Start service from CUI_ACCESSIBILITY_SOCKET when it is set and non-empty;
 * a no-op otherwise. Distinct from cui_accessibility_serve so an explicit stop
 * is not overridden by the environment. */
CUI_API void cui_accessibility_serve_from_env(cui_ctx *ui);

#ifdef __cplusplus
}
#endif

#endif /* CUI_ACCESSIBILITY_H */
