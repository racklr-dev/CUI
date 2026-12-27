/* Disabled definitions for the accessibility public APIs when CUI_ACCESSIBILITY
 * is off. The header always exposes them, so the library must still link with
 * the option off; these are the no-op bodies. (The IME APIs live in
 * src/accessibility/cui_ime.c, which is compiled unconditionally, so
 * cui_ime_set_caret always has a definition.) */
#include "cui_internal.h"

#ifndef CUI_ACCESSIBILITY
uint32_t cui_accessibility_tree(cui_ctx *ui, cui_semantic_node *out, uint32_t cap) { (void)ui; (void)out; (void)cap; return 0; }
bool cui_accessibility_perform(cui_ctx *ui, const cui_semantic_request *request) { (void)ui; (void)request; return false; }
void cui_set_accessibility_provider(cui_ctx *ui, const cui_accessibility_provider *p) { (void)ui; (void)p; }
void cui_semantics_test_id(cui_ctx *ui, const char *test_id) { (void)ui; (void)test_id; }
void cui_semantics_record(cui_ctx *ui, cui_id id, cui_semantic_role role, const char *name, uint8_t state, const char *test_id) { (void)ui; (void)id; (void)role; (void)name; (void)state; (void)test_id; }
void cui_accessibility_serve(cui_ctx *ui, const char *socket_path) { (void)ui; (void)socket_path; }
void cui_accessibility_serve_from_env(cui_ctx *ui) { (void)ui; }
#endif

#ifndef CUI_IME
void cui_set_ime(cui_ctx *ui, const cui_ime_iface *iface) { (void)ui; (void)iface; }
bool cui_ime_set_caret(cui_ctx *ui, const cui_ime_caret *caret) { (void)ui; (void)caret; return false; }
bool cui_ime_compose(cui_ctx *ui, const cui_ime_composition *composition) { (void)ui; (void)composition; return false; }
#endif
