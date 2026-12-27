/* IME plumbing: the host's caret and composition hooks (upstream issue #229).
 *
 * A text field reports its caret rect and the composition in flight to the
 * installed cui_ime_iface; the host maps them to its own text-input protocol
 * (Wayland zwp_text_input_v3, an Android IME, a test harness) and commits text
 * back through cui_ime_compose. CUI keeps no protocol of its own.
 *
 * Built behind CUI_IME; with the option off this file is not compiled and no
 * caret or composition is reported. */
#include "../cui_internal.h"
#include "cui/cui_ime.h"

#ifdef CUI_IME
void cui_set_ime(cui_ctx *ui, const cui_ime_iface *iface) {
    if (!iface) { ui->ime_set = false; return; }
    ui->ime = *iface;
    ui->ime_set = true;
}

bool cui_ime_set_caret(cui_ctx *ui, const cui_ime_caret *caret) {
    if (!caret || !ui->ime_set || !ui->ime.caret) return false;
    /* the contract (cui_ime.h) is false when no text field holds focus: the caret's session
     * is the focused field's id, so a mismatch means this report is not a focused field's */
    if (ui->focus != (cui_id)caret->session) return false;
    ui->ime.caret(ui->ime.user, caret);
    ui->ime_caret = *caret;
    ui->ime_caret_valid = true;
    return true;
}

bool cui_ime_compose(cui_ctx *ui, const cui_ime_composition *composition) {
    if (!composition || !ui->ime_set || !ui->ime.composition) return false;
    ui->ime.composition(ui->ime.user, composition);
    return true;
}
#endif /* CUI_IME */
