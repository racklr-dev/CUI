/* Input method support: caret and composition for text fields.
 *
 * A text field that takes non-Latin input (CJK, Indic, ...) needs the host's
 * input method to know where the caret is and to receive the composition the
 * user is typing before it is committed. This header is the second half of
 * upstream issue #229 (yappologistic/CUI#229): CUI reports the caret rect of
 * the focused text field and the in-flight composition to a host iface, and
 * the host commits or replaces text through cui_ime_compose.
 *
 * Like the accessibility half this is opt-in and dependency-free: behind the
 * CUI_IME compile option, C99, no Wayland or zwp_text_input_v3 types cross
 * the API — the host maps caret/composition to its own text-input protocol.
 * See docs/accessibility.md. */
#ifndef CUI_IME_H
#define CUI_IME_H

#include "cui.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Where the focused text field's caret is, in window points, for the host to
 * place its text-input surface. session changes when focus moves to a new
 * field, so a host can reset its composition. (#229's cui_ime_caret.) */
typedef struct cui_ime_caret {
    uint64_t session;
    float rect[4];            /* x, y, w, h of the caret line box */
} cui_ime_caret;

/** The composition in flight: preedit is what is being composed, deletion is
 * how many characters precede it to replace, commit is the text to insert on
 * accept. session matches the caret's. (#229's cui_ime_composition.) */
typedef struct cui_ime_composition {
    uint64_t session;
    uint32_t deletion;
    const char *commit;
    const char *preedit;
} cui_ime_composition;

/** The host contract (upstream #229): install an iface and CUI calls caret
 * when the focused text field's caret moves and composition when the in-flight
 * text changes. NULL removes it. */
typedef struct cui_ime_iface {
    void *user;
    void (*caret)(void *user, const cui_ime_caret *caret);
    void (*composition)(void *user, const cui_ime_composition *composition);
} cui_ime_iface;

/** Install or remove (NULL) the host IME iface. */
CUI_API void cui_set_ime(cui_ctx *ui, const cui_ime_iface *iface);

/** Report the caret of the focused text field to the host iface. Called by
 * CUI when focus or the caret moves; apps may also call it to force an update.
 * Returns false when no text field holds focus. */
CUI_API bool cui_ime_set_caret(cui_ctx *ui, const cui_ime_caret *caret);

/** Send a composition (preedit/deletion/commit) to the host iface. Returns false when
 * no iface is installed. This forwards the composition; it does not apply or replace
 * field text itself — the host owns applying a committed composition. */
CUI_API bool cui_ime_compose(cui_ctx *ui, const cui_ime_composition *composition);

#ifdef __cplusplus
}
#endif

#endif /* CUI_IME_H */
