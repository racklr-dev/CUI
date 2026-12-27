/* Semantics: what the components on screen are, for a test or for a bridge to assistive technology.
 *
 * A component says it while it builds (cui__say), because its options and its value are only at
 * hand there. The core and the components only follow ui->semantics, which cui_semantics_enable
 * sets, so an app that links CUI statically and never calls it has nothing of this file. */
#include "cui_internal.h"

/* Strings are kept as offsets while a frame builds, since the text moves when it grows. */
typedef struct { cui_semantics_node node; cui_id layer; int at, name, value; } cui__sem_entry;

/* One frame's components and their text. */
typedef struct {
    cui__sem_entry *items; int count, cap;
    char *text; int text_len, text_cap;
} cui__sem_frame;

typedef struct {
    cui__sem_hooks hooks;       /* first: ui->semantics points at it */
    cui__sem_frame done, next;  /* the last finished frame, and the one that builds */
    bool building;              /* false until a frame begins: the rest of one would look like all of it */
} cui__semantics;

enum { CUI__SEM_NO_TEXT = -1, CUI__SEM_TEXT_MAX = 1 << 29 };

/** Copy len bytes into the frame's text, or none when there is no text or no room. */
static int cui__sem_copy(cui_ctx *ui, cui__sem_frame *f, const char *s, size_t len) {
    if (!s || len >= (size_t)(CUI__SEM_TEXT_MAX - f->text_len)) return CUI__SEM_NO_TEXT;
    int at = f->text_len, need = (int)len + 1;
    CUI__GROW(ui, f->text, f->text_len, f->text_cap, need);
    memcpy(f->text + at, s, len);
    f->text[at + (int)len] = 0;
    f->text_len += need;
    return at;
}

static void cui__sem_begin(cui_ctx *ui) {
    cui__semantics *s = (cui__semantics *)ui->semantics;
    s->next.count = 0;
    s->next.text_len = 0;
    s->building = true;
}

static void cui__sem_say(cui_ctx *ui, int node, cui_role role, uint32_t state, const char *name, int name_len, const char *value) {
    cui__semantics *s = (cui__semantics *)ui->semantics;
    if (!s->building || s->hooks.quiet) return;
    if (ui->mb_depth > 0 && ui->mb_stack[ui->mb_depth - 1].disabled_pushed) return;   /* in a dialog that fades out */
    cui__sem_frame *f = &s->next;
    CUI__GROW(ui, f->items, f->count, f->cap, 1);
    /* a component may say it after the ones inside it: it knows its value last */
    int k = f->count++;
    for (; k > 0 && f->items[k - 1].at > node; k--) f->items[k] = f->items[k - 1];
    cui__sem_entry *e = &f->items[k];
    memset(e, 0, sizeof *e);
    e->at = node;
    e->node.id = ui->nodes[node].id;
    e->node.role = role;
    e->node.state = state;
    e->layer = ui->current_layer;
    e->name = cui__sem_copy(ui, f, name && name_len != 0 && *name ? name : NULL, name_len < 0 && name ? strlen(name) : (size_t)name_len);
    e->value = cui__sem_copy(ui, f, value, value ? strlen(value) : 0);
}

/** Whether the layer can be used now: the same rule as for Tab under a modal, and else no popup that
 * closes, nor one inside it. */
static bool cui__sem_reachable(cui_ctx *ui, cui_id layer) {
    if (ui->modal.id) return cui__layer_in_modal(ui, layer, ui->modal.id, false);
    for (int depth = 0; depth <= ui->popup_count; depth++) {
        cui_popup *popup = cui__popup_get(ui, layer, false);
        if (!popup) return true;
        if (!popup->open) return false;
        layer = popup->parent_layer;
    }
    return false;
}

/* The frame's hits by id, so that a long list does not search all of them for each of its rows. */
typedef struct { const cui_hit **slots; uint32_t mask; } cui__sem_places;

/** Where the id is, or the free slot where it belongs. */
static const cui_hit **cui__sem_slot(const cui__sem_places *p, cui_id id) {
    uint32_t i = (id * 2654435769u) >> 7 & p->mask;
    while (p->slots[i] && p->slots[i]->id != id) i = (i + 1) & p->mask;
    return &p->slots[i];
}

/** The parts of the components in view. Of several with one id the first counts: that is the outer one. */
static cui__sem_places cui__sem_find_places(cui_ctx *ui) {
    uint32_t size = 16;
    while (size < (uint32_t)ui->hit_count * 2) size *= 2;
    cui__sem_places p = { cui__frame_alloc(ui, size * sizeof *p.slots), size - 1 };
    for (int i = 0; i < ui->hit_count; i++) {
        const cui_hit *h = &ui->hits[i];
        if (!(h->flags & CUI_NF_INTERACTIVE)) continue;
        const cui_hit **slot = cui__sem_slot(&p, h->id);
        if (!*slot) *slot = h;
    }
    return p;
}

/** The frame is laid out and painted, and the focus is where it stays: complete the nodes and show them. */
static void cui__sem_finish(cui_ctx *ui) {
    cui__semantics *s = (cui__semantics *)ui->semantics;
    if (!s->building) return;
    s->building = false;
    cui__sem_frame f = s->next;
    int kept = 0;
    cui__sem_places places = cui__sem_find_places(ui);
    for (int i = 0; i < f.count; i++) {
        cui__sem_entry e = f.items[i];
        if (!cui__sem_reachable(ui, e.layer)) continue;
        const cui_hit *place = *cui__sem_slot(&places, e.node.id);
        if (place) e.node.bounds = place->rect;
        else e.node.state |= CUI_STATE_OFFSCREEN;
        if (ui->focus && e.node.id == ui->focus) e.node.state |= CUI_STATE_FOCUSED;
        e.node.name = e.name == CUI__SEM_NO_TEXT ? NULL : f.text + e.name;
        e.node.value = e.value == CUI__SEM_NO_TEXT ? NULL : f.text + e.value;
        f.items[kept++] = e;
    }
    f.count = kept;
    s->next = s->done;
    s->done = f;
}

static void cui__sem_free(cui_ctx *ui) {
    cui__semantics *s = (cui__semantics *)ui->semantics;
    cui__free(ui, s->done.items); cui__free(ui, s->done.text);
    cui__free(ui, s->next.items); cui__free(ui, s->next.text);
    cui__free(ui, s);
    ui->semantics = NULL;
}

void cui_semantics_enable(cui_ctx *ui, bool enabled) {
    if (enabled == (ui->semantics != NULL)) return;
    if (!enabled) { cui__sem_free(ui); return; }
    cui__semantics *s = cui__alloc(ui, sizeof *s);
    memset(s, 0, sizeof *s);
    s->hooks = (cui__sem_hooks){ cui__sem_begin, cui__sem_say, cui__sem_finish, cui__sem_free, false };
    ui->semantics = &s->hooks;
}

int cui_semantics_count(cui_ctx *ui) {
    return ui->semantics ? ((cui__semantics *)ui->semantics)->done.count : 0;
}

const cui_semantics_node *cui_semantics_at(cui_ctx *ui, int index) {
    if (index < 0 || index >= cui_semantics_count(ui)) return NULL;
    return &((cui__semantics *)ui->semantics)->done.items[index].node;
}
