/* What components say about themselves (cui_semantics_*), read without a window. */
#include <cui/cui.h>
#include <stdio.h>
#include <string.h>

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

typedef void (*build_fn)(cui_ctx *ui, void *user);

static void frame(cui_ctx *ui, build_fn build, void *user) {
    cui_begin_frame(ui, 1.0f / 60);
    build(ui, user);
    cui_end_frame(ui);
}

static cui_ctx *context(bool enabled) {
    cui_ctx *ui = cui_create(NULL);        /* no window and no renderer */
    cui_set_viewport(ui, 400, 300, 1);
    cui_set_reduced_motion(ui, true);
    cui_semantics_enable(ui, enabled);
    return ui;
}

static const cui_semantics_node *named(cui_ctx *ui, const char *name) {
    for (int i = 0; i < cui_semantics_count(ui); i++) {
        const cui_semantics_node *n = cui_semantics_at(ui, i);
        if (n->name && !strcmp(n->name, name)) return n;
    }
    return NULL;
}

static const cui_semantics_node *by_id(cui_ctx *ui, cui_id id) {
    for (int i = 0; i < cui_semantics_count(ui); i++)
        if (cui_semantics_at(ui, i)->id == id) return cui_semantics_at(ui, i);
    return NULL;
}

static bool has_state(const cui_semantics_node *n, uint32_t state) { return n && (n->state & state) == state; }
static bool lacks_state(const cui_semantics_node *n, uint32_t state) { return n && !(n->state & state); }

/* whether any string that is given out holds the text */
static bool says(cui_ctx *ui, const char *text) {
    for (int i = 0; i < cui_semantics_count(ui); i++) {
        const cui_semantics_node *n = cui_semantics_at(ui, i);
        if ((n->name && strstr(n->name, text)) || (n->value && strstr(n->value, text))) return true;
    }
    return false;
}

static void click(cui_ctx *ui, build_fn build, void *user, float x, float y) {
    cui_input_mouse_move(ui, x, y);
    frame(ui, build, user);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    frame(ui, build, user);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    frame(ui, build, user);
}

static cui_vec2 center(cui_rect r) { return (cui_vec2){ r.x + r.w / 2, r.y + r.h / 2 }; }

/* ---- a small form ---- */

typedef struct { char name[64]; bool news; cui_id name_id, news_id, save_id; } form;

static void build_form(cui_ctx *ui, void *user) {
    form *f = user;
    cui_column(ui, .pad = 24, .gap = 12) {
        cui_input(ui, "name", f->name, sizeof f->name, .label = "Name", .placeholder = "Ada Lovelace");
        f->name_id = cui_last_id(ui);
        cui_checkbox(ui, "Send me news", &f->news);
        f->news_id = cui_last_id(ui);
        cui_button(ui, "Save");
        f->save_id = cui_last_id(ui);
    }
}

static void test_form(void) {
    cui_ctx *ui = context(true);
    form f = { .name = "Ada" };
    CHECK(cui_semantics_count(ui) == 0 && !cui_semantics_at(ui, 0));   /* before the first frame */
    frame(ui, build_form, &f);
    CHECK(cui_semantics_count(ui) == 3);
    CHECK(!cui_semantics_at(ui, -1) && !cui_semantics_at(ui, 3));
    const cui_semantics_node *name = cui_semantics_at(ui, 0), *news = cui_semantics_at(ui, 1), *save = cui_semantics_at(ui, 2);
    CHECK(name && name->role == CUI_ROLE_TEXT_FIELD && name->id == f.name_id && name->state == 0);
    CHECK(name && !strcmp(name->name, "Name") && !strcmp(name->value, "Ada"));
    CHECK(news && news->role == CUI_ROLE_CHECKBOX && news->id == f.news_id && news->state == 0);
    CHECK(news && !strcmp(news->name, "Send me news") && !news->value);
    CHECK(save && save->role == CUI_ROLE_BUTTON && save->id == f.save_id && save->state == 0);
    CHECK(save && !strcmp(save->name, "Save") && !save->value);
    for (int i = 0; i < cui_semantics_count(ui); i++) {
        cui_rect r = cui_semantics_at(ui, i)->bounds;
        CHECK(r.w > 0 && r.h > 0 && r.x >= 24 && r.y >= 24);
    }
    CHECK(name && news && save && name->bounds.y < news->bounds.y && news->bounds.y < save->bounds.y);
    cui_destroy(ui);
}

/* the frame that answers the click says so, not the one after it */
static void test_toggle_same_frame(void) {
    cui_ctx *ui = context(true);
    form f = { 0 };
    frame(ui, build_form, &f);
    cui_vec2 at = center(cui_get_rect(ui, f.news_id));
    click(ui, build_form, &f, at.x, at.y);
    CHECK(f.news && has_state(by_id(ui, f.news_id), CUI_STATE_CHECKED));
    click(ui, build_form, &f, at.x, at.y);
    CHECK(!f.news && lacks_state(by_id(ui, f.news_id), CUI_STATE_CHECKED));
    cui_destroy(ui);
}

/* ---- names ---- */

static void build_names(cui_ctx *ui, void *user) {
    (void)user;
    char label[32], value[32];               /* gone, and overwritten, before the frame ends */
    snprintf(label, sizeof label, "Row %d##b", 7);
    snprintf(value, sizeof value, "seven");
    cui_column(ui, .pad = 8) {
        cui_button(ui, label);
        cui_button(ui, "Mail (3)###mail");
        cui_icon_button(ui, CUI_ICON_X, .tooltip = "Close", .shortcut = "Esc");
        cui_icon_button(ui, CUI_ICON_CHECK);
        cui_icon_button(ui, CUI_ICON_PLUS, .tooltip = "Insert ## heading");
        cui_input(ui, "local", value, sizeof value, .placeholder = "A number");
    }
    memset(label, 'z', sizeof label - 1);
    memset(value, 'z', sizeof value - 1);
}

static void test_names(void) {
    cui_ctx *ui = context(true);
    frame(ui, build_names, NULL);
    CHECK(cui_semantics_count(ui) == 6);
    CHECK(named(ui, "Row 7") && named(ui, "Mail (3)"));
    CHECK(named(ui, "Close") && named(ui, "Close")->role == CUI_ROLE_BUTTON);
    const cui_semantics_node *plain = cui_semantics_at(ui, 3), *field = cui_semantics_at(ui, 5);
    CHECK(plain && !plain->name);            /* a glyph is no name */
    CHECK(field && !field->name && field->value && !strcmp(field->value, "seven"));   /* a placeholder is a hint, not a name */
    CHECK(named(ui, "Insert ## heading"));   /* a tooltip has no key: it is read as it shows */
    CHECK(!says(ui, "##b") && !says(ui, "###") && !says(ui, "zzz") && !says(ui, "number"));
    cui_destroy(ui);
}

/* ---- states ---- */

static void build_states(cui_ctx *ui, void *user) {
    (void)user;
    bool on = true, off = false;
    char text[16] = "x", empty[4] = "";
    cui_column(ui, .pad = 8) {
        cui_checkbox(ui, "on", &on);
        cui_checkbox(ui, "some", &on, .indeterminate = true);
        cui_checkbox(ui, "own", &off, .disabled = true);
        cui_disabled_scope(ui, true) {
            cui_button(ui, "scoped");
            cui_input(ui, "scoped field", text, sizeof text, .label = "scoped field");
        }
        cui_button(ui, "busy", .loading = true);
        cui_button(ui, "picked", .selected = true);
        cui_input(ui, "fixed", text, sizeof text, .label = "fixed", .read_only = true);
        cui_input(ui, "wrong", empty, sizeof empty, .label = "wrong##2", .error = "Required");
        cui_textarea(ui, "long", text, sizeof text, .label = "long", .height = 60);
    }
}

static void test_states(void) {
    cui_ctx *ui = context(true);
    cui_set_viewport(ui, 400, 900, 1);
    frame(ui, build_states, NULL);
    CHECK(named(ui, "on") && named(ui, "on")->state == CUI_STATE_CHECKED);
    CHECK(named(ui, "some") && named(ui, "some")->state == CUI_STATE_MIXED);
    CHECK(named(ui, "own") && named(ui, "own")->state == CUI_STATE_DISABLED);
    CHECK(named(ui, "scoped") && named(ui, "scoped")->state == CUI_STATE_DISABLED);
    CHECK(named(ui, "scoped field") && named(ui, "scoped field")->state == CUI_STATE_DISABLED);
    CHECK(named(ui, "busy") && named(ui, "busy")->state == CUI_STATE_BUSY);
    CHECK(named(ui, "picked") && named(ui, "picked")->state == CUI_STATE_SELECTED);
    CHECK(named(ui, "fixed") && named(ui, "fixed")->state == CUI_STATE_READ_ONLY);
    CHECK(named(ui, "wrong") && named(ui, "wrong")->state == CUI_STATE_INVALID);
    CHECK(named(ui, "wrong") && named(ui, "wrong")->value && !*named(ui, "wrong")->value);   /* empty, not unknown */
    CHECK(named(ui, "long") && named(ui, "long")->state == CUI_STATE_MULTILINE);
    cui_destroy(ui);
}

/* ---- passwords ---- */

typedef struct { char line[32], area[32]; cui_id line_id; } secrets;

static void build_passwords(cui_ctx *ui, void *user) {
    secrets *s = user;
    cui_column(ui, .pad = 20, .gap = 8) {
        cui_input(ui, "pw", s->line, sizeof s->line, .label = "Password", .password = true);
        s->line_id = cui_last_id(ui);
        cui_textarea(ui, "key", s->area, sizeof s->area, .label = "Key", .password = true, .height = 60);
    }
}

static uint32_t drawn(cui_ctx *ui) {
    const cui_draw_data *d = cui_get_draw_data(ui);
    const unsigned char *p = (const unsigned char *)d->vertices;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < (size_t)d->vertex_count * sizeof *d->vertices; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

/* Two windows that differ only in the password draw the same while it is masked, and something
 * else once the eye button shows it: so the test knows that the text was on screen. */
static void test_passwords(void) {
    cui_ctx *ui[2] = { context(true), context(true) };
    secrets s[2] = { { .line = "open sesame", .area = "private words" }, { .line = "shut simsim", .area = "private words" } };
    bool was_masked = false, was_shown = false;
    for (int step = 0; step < 16; step++) {
        for (int k = 0; k < 2; k++) {
            cui_rect r = cui_get_rect(ui[k], s[k].line_id);
            if (step == 4) cui_input_mouse_move(ui[k], r.x + r.w - 18, r.y + r.h / 2);
            if (step == 8) cui_input_mouse_button(ui[k], CUI_MOUSE_LEFT, true);
            if (step == 9) cui_input_mouse_button(ui[k], CUI_MOUSE_LEFT, false);
            frame(ui[k], build_passwords, &s[k]);
            const cui_semantics_node *line = named(ui[k], "Password"), *area = named(ui[k], "Key");
            CHECK(has_state(line, CUI_STATE_PASSWORD) && !line->value);
            CHECK(has_state(area, CUI_STATE_PASSWORD | CUI_STATE_MULTILINE) && !area->value);
            CHECK(!says(ui[k], "sesame") && !says(ui[k], "simsim") && !says(ui[k], "private"));
        }
        bool same = drawn(ui[0]) == drawn(ui[1]);
        if (step < 8) was_masked = same;
        else if (!same) was_shown = true;
    }
    CHECK(was_masked && was_shown);
    cui_destroy(ui[0]);
    cui_destroy(ui[1]);
}

/* ---- order ---- */

static void build_order(cui_ctx *ui, void *user) {
    char *text = user;
    cui_button(ui, "before");
    cui_input(ui, "pw", text, 16, .label = "Password", .password = true);
    cui_search(ui, "find", text, 16, .label = "Find");
    cui_button(ui, "after");
}

/* a field comes before the buttons inside it, which it builds before it knows its value */
static void test_order(void) {
    cui_ctx *ui = context(true);
    char text[16] = "abc";
    frame(ui, build_order, text);
    static const cui_role roles[] = { CUI_ROLE_BUTTON, CUI_ROLE_TEXT_FIELD, CUI_ROLE_BUTTON,
                                      CUI_ROLE_TEXT_FIELD, CUI_ROLE_BUTTON, CUI_ROLE_BUTTON };
    CHECK(cui_semantics_count(ui) == 6);
    for (int i = 0; i < cui_semantics_count(ui) && i < 6; i++) CHECK(cui_semantics_at(ui, i)->role == roles[i]);
    CHECK(named(ui, "before") == cui_semantics_at(ui, 0) && named(ui, "after") == cui_semantics_at(ui, 5));
    /* its clear button empties the field: the same frame says so */
    cui_vec2 at = center(cui_semantics_at(ui, 4)->bounds);
    click(ui, build_order, text, at.x, at.y);
    CHECK(!*text && named(ui, "Find") && named(ui, "Find")->value && !*named(ui, "Find")->value);
    cui_destroy(ui);
}

/* ---- focus, geometry ---- */

typedef struct { char a[8], b[8]; cui_id a_id, b_id; float top; bool move; } fields;

static void build_fields(cui_ctx *ui, void *user) {
    fields *f = user;
    cui_column(ui, .pad = 10, .gap = 8) {
        cui_gap(ui, f->top);
        cui_input(ui, "a", f->a, sizeof f->a, .label = "a");
        f->a_id = cui_last_id(ui);
        if (f->move) cui_focus_id(ui, f->b_id);
        cui_input(ui, "b", f->b, sizeof f->b, .label = "b");
        f->b_id = cui_last_id(ui);
    }
}

static void test_focus_and_bounds(void) {
    cui_ctx *ui = context(true);
    cui_set_viewport(ui, 400, 300, 2);
    fields f = { .top = 10 };
    frame(ui, build_fields, &f);
    CHECK(lacks_state(named(ui, "a"), CUI_STATE_FOCUSED) && lacks_state(named(ui, "b"), CUI_STATE_FOCUSED));
    cui_focus_id(ui, f.a_id);                /* the id that is given out is one CUI takes */
    frame(ui, build_fields, &f);
    frame(ui, build_fields, &f);
    CHECK(has_state(named(ui, "a"), CUI_STATE_FOCUSED) && lacks_state(named(ui, "b"), CUI_STATE_FOCUSED));
    f.move = true;                           /* the focus leaves a after a was built */
    frame(ui, build_fields, &f);
    int focused = 0;
    for (int i = 0; i < cui_semantics_count(ui); i++) {
        const cui_semantics_node *n = cui_semantics_at(ui, i);
        if (n->state & CUI_STATE_FOCUSED) { focused++; CHECK(n->id == cui_focused_id(ui)); }
    }
    CHECK(focused == 1 && cui_focused_id(ui) == f.b_id && has_state(named(ui, "b"), CUI_STATE_FOCUSED));
    f.move = false;
    float before = named(ui, "a") ? named(ui, "a")->bounds.y : 0;
    f.top = 70;                              /* this frame's place, not the last one's */
    frame(ui, build_fields, &f);
    CHECK(named(ui, "a") && named(ui, "a")->bounds.y == before + 60);
    cui_destroy(ui);
}

static void build_scroll(cui_ctx *ui, void *user) {
    (void)user;
    cui_scroll(ui, .id = "list", .height = CUI_PX(100)) {
        for (int i = 0; i < 12; i++) {
            cui_push_id_int(ui, i);
            cui_button(ui, i == 0 ? "first" : i == 11 ? "last" : "row");
            cui_pop_id(ui);
        }
    }
}

static void test_scrolled_out(void) {
    cui_ctx *ui = context(true);
    frame(ui, build_scroll, NULL);
    CHECK(cui_semantics_count(ui) == 12);    /* built, so it is there, whether it shows or not */
    CHECK(lacks_state(named(ui, "first"), CUI_STATE_OFFSCREEN) && named(ui, "first")->bounds.h > 0);
    CHECK(has_state(named(ui, "last"), CUI_STATE_OFFSCREEN) && named(ui, "last")->bounds.h == 0);
    cui_destroy(ui);
}

/* ---- layers ---- */

typedef struct { bool open; } page;

static void build_page(cui_ctx *ui, void *user) {
    page *p = user;
    cui_button(ui, "behind");
    cui_dialog(ui, "Delete?", &p->open) { cui_button(ui, "inside"); }
}

static void test_dialog(void) {
    cui_ctx *ui = context(true);
    cui_set_reduced_motion(ui, false);
    page p = { false };
    frame(ui, build_page, &p);
    CHECK(named(ui, "behind") && !named(ui, "inside"));
    p.open = true;
    frame(ui, build_page, &p);               /* the page was built before the dialog that covers it */
    CHECK(!named(ui, "behind") && named(ui, "inside"));
    for (int i = 0; i < 40; i++) frame(ui, build_page, &p);
    CHECK(!named(ui, "behind") && lacks_state(named(ui, "inside"), CUI_STATE_DISABLED | CUI_STATE_OFFSCREEN));
    p.open = false;                          /* it is still drawn while it fades */
    frame(ui, build_page, &p);
    CHECK(cui_needs_redraw(ui));
    CHECK(named(ui, "behind") && !named(ui, "inside"));
    cui_destroy(ui);
}

static void build_popovers(cui_ctx *ui, void *user) {
    (void)user;
    cui_button(ui, "More");
    cui_popover(ui, "outer") {
        cui_button(ui, "in outer");
        cui_popover(ui, "inner") { cui_button(ui, "in inner"); }
        if (cui_key_pressed(ui, CUI_KEY_F2)) cui_popover_open(ui, "inner");
    }
    if (cui_key_pressed(ui, CUI_KEY_F3)) cui_popover_close(ui, "outer");
}

static void press(cui_ctx *ui, build_fn build, void *user, cui_key key) {
    cui_input_key(ui, key, true, 0);
    frame(ui, build, user);
    cui_input_key(ui, key, false, 0);
}

static void test_popovers(void) {
    cui_ctx *ui = context(true);
    cui_set_reduced_motion(ui, false);
    frame(ui, build_popovers, NULL);
    CHECK(named(ui, "More") && cui_semantics_count(ui) == 1);
    cui_popover_open(ui, "outer");
    frame(ui, build_popovers, NULL);
    press(ui, build_popovers, NULL, CUI_KEY_F2);
    for (int i = 0; i < 3; i++) frame(ui, build_popovers, NULL);
    CHECK(named(ui, "More") && named(ui, "in outer") && named(ui, "in inner"));
    press(ui, build_popovers, NULL, CUI_KEY_F3);   /* closes the outer one; the inner one is still marked open */
    CHECK(named(ui, "More") && !named(ui, "in outer") && !named(ui, "in inner"));
    cui_destroy(ui);
}

static void build_palette(cui_ctx *ui, void *user) {
    static const cui_command commands[] = { { .title = "Open" }, { .title = "Save" } };
    cui_button(ui, "behind");
    cui_command_palette(ui, user, commands, 2);
}

static void test_palette(void) {
    cui_ctx *ui = context(true);
    cui_set_reduced_motion(ui, false);
    bool open = true;
    for (int i = 0; i < 3; i++) frame(ui, build_palette, &open);
    cui_input_text(ui, "sav");
    frame(ui, build_palette, &open);
    CHECK(says(ui, "sav") && !named(ui, "behind"));
    press(ui, build_palette, &open, CUI_KEY_ESCAPE);
    CHECK(!open && cui_needs_redraw(ui));    /* it fades, and takes no more input */
    CHECK(!says(ui, "sav") && named(ui, "behind") && cui_semantics_count(ui) == 1);
    cui_destroy(ui);
}

/* picking a command closes the palette; like a dialog's own button, that shows in the next frame */
static void test_palette_pick(void) {
    cui_ctx *ui = context(true);
    cui_set_reduced_motion(ui, false);
    bool open = true;
    for (int i = 0; i < 3; i++) frame(ui, build_palette, &open);
    cui_input_text(ui, "sav");
    frame(ui, build_palette, &open);
    press(ui, build_palette, &open, CUI_KEY_ENTER);
    CHECK(!open);
    frame(ui, build_palette, &open);
    CHECK(!says(ui, "sav") && named(ui, "behind"));
    cui_destroy(ui);
}

/* The platform's hooks run while components build, so an app may turn this on or off there. */
static bool toggle_to, toggle_armed;
static void toggle_on_caret(void *user, cui_rect caret) {
    (void)caret;
    if (toggle_armed) { toggle_armed = false; cui_semantics_enable(user, toggle_to); }
}

static void test_toggle_in_hook(void) {
    for (int to = 0; to < 2; to++) {
        cui_ctx *ui = context(!to);
        cui_set_reduced_motion(ui, false);
        cui_set_platform(ui, &(cui_platform_iface){ .user = ui, .set_text_input_rect = toggle_on_caret });
        bool open = true;
        for (int i = 0; i < 3; i++) frame(ui, build_palette, &open);
        toggle_to = to;
        toggle_armed = true;
        frame(ui, build_palette, &open);
        CHECK(!toggle_armed);                /* the palette's field told its caret */
        CHECK(cui_semantics_count(ui) == 0);
        frame(ui, build_palette, &open);
        CHECK(cui_semantics_count(ui) == to);
        cui_destroy(ui);
    }
}

/* ---- the result's life ---- */

static void test_life(void) {
    cui_ctx *ui = context(false), *other = context(true);
    form f = { .name = "Ada" };
    frame(ui, build_form, &f);
    CHECK(cui_semantics_count(ui) == 0 && !cui_semantics_at(ui, 0));   /* off until the app asks */
    frame(other, build_form, &f);
    CHECK(cui_semantics_count(ui) == 0 && cui_semantics_count(other) == 3);

    /* the last finished frame's result stays while the next one is built: cui_app_frame
     * returns in the middle of a frame, so an app that uses it has no other moment */
    const cui_semantics_node *name = named(other, "Name");
    cui_begin_frame(other, 1.0f / 60);
    CHECK(cui_semantics_count(other) == 3 && named(other, "Name") == name && !strcmp(name->value, "Ada"));
    cui_button(other, "Another");
    CHECK(cui_semantics_count(other) == 3 && !strcmp(name->value, "Ada") && !named(other, "Another"));
    cui_end_frame(other);
    CHECK(cui_semantics_count(other) == 1 && named(other, "Another"));   /* the form is gone */

    cui_begin_frame(ui, 1.0f / 60);          /* asked for in the middle of a frame: from the next one on */
    cui_button(ui, "early");
    cui_semantics_enable(ui, true);
    cui_button(ui, "late");
    cui_end_frame(ui);
    CHECK(cui_semantics_count(ui) == 0);
    frame(ui, build_form, &f);
    CHECK(cui_semantics_count(ui) == 3);
    cui_semantics_enable(ui, true);          /* again changes nothing */
    CHECK(cui_semantics_count(ui) == 3);
    cui_begin_frame(ui, 1.0f / 60);
    cui_button(ui, "early");
    cui_semantics_enable(ui, false);
    cui_button(ui, "late");
    cui_end_frame(ui);
    CHECK(cui_semantics_count(ui) == 0 && !cui_semantics_at(ui, 0));
    cui_destroy(ui);
    cui_destroy(other);
}

enum { MANY = 700 };

static void many_name(char *out, size_t cap, int i) { snprintf(out, cap, "field %d", i * 7); }
static void many_value(char *out, size_t cap, int i) { snprintf(out, cap, "%d%*s", i, i % 150, "x"); }

/* a search field says its clear button first, but is painted before it */
static void build_many(cui_ctx *ui, void *user) {
    (void)user;
    char name[32], value[200];
    cui_column(ui, .gap = 2) for (int i = 0; i < MANY; i++) {
        many_name(name, sizeof name, i);
        many_value(value, sizeof value, i);
        cui_push_id_int(ui, i);
        cui_search(ui, "f", value, sizeof value, .label = name);
        cui_pop_id(ui);
    }
}

static void test_many(void) {
    cui_ctx *ui = context(true);
    cui_set_viewport(ui, 400, 80000, 1);
    frame(ui, build_many, NULL);
    int fields = 0;
    bool same = true, in_order = true;
    float y = -1;
    for (int i = 0; i < cui_semantics_count(ui); i++) {
        const cui_semantics_node *n = cui_semantics_at(ui, i);
        if (n->role != CUI_ROLE_TEXT_FIELD) continue;
        char name[32], value[200];
        many_name(name, sizeof name, fields);
        many_value(value, sizeof value, fields);
        same = same && n->name && !strcmp(n->name, name) && n->value && !strcmp(n->value, value);
        in_order = in_order && n->bounds.w > 100 && n->bounds.y > y;
        y = n->bounds.y;
        fields++;
    }
    CHECK(fields == MANY && same && in_order);
    cui_destroy(ui);
}

int main(void) {
    test_form();
    test_toggle_same_frame();
    test_names();
    test_states();
    test_passwords();
    test_order();
    test_focus_and_bounds();
    test_scrolled_out();
    test_dialog();
    test_popovers();
    test_palette();
    test_palette_pick();
    test_toggle_in_hook();
    test_life();
    test_many();
    printf("%d semantics checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
