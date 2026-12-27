#include <cui/cui.h>
#include <cui/cui_accessibility.h>
#include <cui/cui_render.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "../src/accessibility/cui_a11y_wire.h"

static int checks, failed;
#define CHECK(condition) do { checks++; if (!(condition)) { failed++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static const cui_semantic_node *find(const cui_semantic_node *nodes, uint32_t count,
                                     cui_semantic_role role, const char *name) {
    for (uint32_t i = 0; i < count; i++)
        if (nodes[i].role == role && (name == NULL || (nodes[i].name && strcmp(nodes[i].name, name) == 0)))
            return &nodes[i];
    return NULL;
}

static void test_tree(cui_ctx *ui) {
    static cui_semantic_node nodes[64];
    bool checked = true;
    char buf[16] = "hello";
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_checkbox(ui, "Enable", &checked);
    cui_input(ui, "name", buf, sizeof buf);
    cui_link(ui, "docs");
    cui_separator(ui);
    cui_list_item(ui, "row");
    cui_end_frame(ui);
    uint32_t count = cui_accessibility_tree(ui, nodes, 64);
    CHECK(count >= 6);
    const cui_semantic_node *b = find(nodes, count, CUI_SEMANTIC_BUTTON, "Save");
    const cui_semantic_node *c = find(nodes, count, CUI_SEMANTIC_CHECKBOX, "Enable");
    const cui_semantic_node *t = find(nodes, count, CUI_SEMANTIC_TEXT_FIELD, NULL);
    const cui_semantic_node *l = find(nodes, count, CUI_SEMANTIC_LINK, "docs");
    CHECK(b != NULL && c != NULL && t != NULL && l != NULL);
    CHECK(c && (c->state & CUI_SEM_CHECKED) != 0);
    CHECK(t && t->value && strcmp(t->value, "hello") == 0);
    bool saw_sep = false, saw_item = false;
    for (uint32_t i = 0; i < count; i++) {
        if (nodes[i].role == CUI_SEMANTIC_SEPARATOR) saw_sep = true;
        if (nodes[i].role == CUI_SEMANTIC_LIST_ITEM) saw_item = true;
        CHECK(nodes[i].id != 0);
        if (nodes[i].role != CUI_SEMANTIC_SEPARATOR)   /* a hairline has no area */
            CHECK(nodes[i].bounds[2] > 0 && nodes[i].bounds[3] > 0);
    }
    CHECK(saw_sep && saw_item);
    /* ids are unique within a frame */
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t j = i + 1; j < count; j++)
            CHECK(nodes[i].id != nodes[j].id);
}

static void test_stable_ids(cui_ctx *ui) {
    static cui_semantic_node a[16], b[16];
    bool checked = false;
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_checkbox(ui, "Enable", &checked);
    cui_end_frame(ui);
    uint32_t na = cui_accessibility_tree(ui, a, 16);
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_checkbox(ui, "Enable", &checked);
    cui_end_frame(ui);
    uint32_t nb = cui_accessibility_tree(ui, b, 16);
    CHECK(na == nb && na >= 2);
    for (uint32_t i = 0; i < na; i++) CHECK(a[i].id == b[i].id);
}

static void test_test_id(cui_ctx *ui) {
    static cui_semantic_node nodes[8];
    cui_begin_frame(ui, 0.016f);
    cui_semantics_test_id(ui, "save-btn");
    cui_button(ui, "Save");
    cui_end_frame(ui);
    uint32_t count = cui_accessibility_tree(ui, nodes, 8);
    const cui_semantic_node *b = find(nodes, count, CUI_SEMANTIC_BUTTON, "Save");
    CHECK(b && b->test_id && strcmp(b->test_id, "save-btn") == 0);
    /* one shot: the next frame without a test_id has none */
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_end_frame(ui);
    count = cui_accessibility_tree(ui, nodes, 8);
    b = find(nodes, count, CUI_SEMANTIC_BUTTON, "Save");
    CHECK(b && b->test_id == NULL);
}

static void test_perform(cui_ctx *ui) {
    static cui_semantic_node nodes[16];
    bool checked = true;
    char buf[16] = "abc";
    bool clicked = false;
    cui_begin_frame(ui, 0.016f);
    clicked = cui_button(ui, "Save");
    cui_checkbox(ui, "Enable", &checked);
    cui_input(ui, "name", buf, sizeof buf);
    cui_button(ui, "Del", .disabled = true);
    cui_end_frame(ui);
    uint32_t count = cui_accessibility_tree(ui, nodes, 16);
    const cui_semantic_node *b = find(nodes, count, CUI_SEMANTIC_BUTTON, "Save");
    const cui_semantic_node *c = find(nodes, count, CUI_SEMANTIC_CHECKBOX, "Enable");
    const cui_semantic_node *t = find(nodes, count, CUI_SEMANTIC_TEXT_FIELD, NULL);
    const cui_semantic_node *d = find(nodes, count, CUI_SEMANTIC_BUTTON, "Del");
    CHECK(b && c && t && d);
    if (b && c && t && d) {
        CHECK(!clicked);
        cui_semantic_request rb = { b->id, CUI_SEMANTIC_ACTIVATE, NULL, 0 };
        cui_semantic_request rc = { c->id, CUI_SEMANTIC_ACTIVATE, NULL, 0 };
        cui_semantic_request rt = { t->id, CUI_SEMANTIC_TEXT_EDIT, "xyz", 0 };
        cui_semantic_request rd = { d->id, CUI_SEMANTIC_ACTIVATE, NULL, 0 };
        CHECK(cui_accessibility_perform(ui, &rb));
        CHECK(cui_accessibility_perform(ui, &rc));
        CHECK(cui_accessibility_perform(ui, &rt));
        CHECK(!cui_accessibility_perform(ui, &rd));
    }
    cui_semantic_request rx = { 0xdeadbeef, CUI_SEMANTIC_ACTIVATE, NULL, 0 };
    CHECK(!cui_accessibility_perform(ui, &rx));
    /* queued actions are polled by the component on the next frame */
    cui_begin_frame(ui, 0.016f);
    clicked = cui_button(ui, "Save");
    cui_checkbox(ui, "Enable", &checked);
    cui_input(ui, "name", buf, sizeof buf);
    cui_button(ui, "Del", .disabled = true);
    cui_end_frame(ui);
    CHECK(clicked);
    CHECK(!checked);
    CHECK(strcmp(buf, "xyz") == 0);
}

static uint32_t g_provider_calls;
static uint32_t g_provider_count;
static void on_tree(void *user, const cui_semantic_node *nodes, uint32_t count) {
    (void)user; (void)nodes;
    g_provider_calls++;
    g_provider_count = count;
}

static void test_provider(cui_ctx *ui) {
    static cui_semantic_node nodes[64];
    cui_accessibility_provider p = { .user = NULL, .tree = on_tree };
    g_provider_calls = 0;
    cui_set_accessibility_provider(ui, &p);
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_end_frame(ui);
    CHECK(g_provider_calls == 1);
    uint32_t count = cui_accessibility_tree(ui, nodes, 64);
    CHECK(g_provider_count == count);
    cui_set_accessibility_provider(ui, NULL);
    cui_begin_frame(ui, 0.016f);
    cui_button(ui, "Save");
    cui_end_frame(ui);
    CHECK(g_provider_calls == 1);
}

static void test_record(cui_ctx *ui) {
    static cui_semantic_node nodes[16];
    cui_begin_frame(ui, 0.016f);
    cui_semantics_record(ui, cui_make_id(ui, "custom-panel"), CUI_SEMANTIC_GROUP, "panel", CUI_SEM_ENABLED, "panel-id");
    cui_end_frame(ui);
    uint32_t count = cui_accessibility_tree(ui, nodes, 16);
    const cui_semantic_node *g = find(nodes, count, CUI_SEMANTIC_GROUP, "panel");
    CHECK(g && (g->state & CUI_SEM_ENABLED) != 0);
    CHECK(g && g->test_id && strcmp(g->test_id, "panel-id") == 0);
}

static int read_exact(int fd, void *p, size_t n) {
    char *b = p;
    while (n) {
        ssize_t r = recv(fd, b, n, 0);
        if (r <= 0) return 0;
        b += r; n -= (size_t)r;
    }
    return 1;
}

static void test_serve(cui_ctx *ui) {
    const char *path = "/tmp/cui-a11y-test.sock";
    bool clicked = false;
    unlink(path);
    cui_accessibility_serve(ui, path);
    cui_begin_frame(ui, 0.016f);
    clicked = cui_button(ui, "Save");
    cui_end_frame(ui);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof addr.sun_path - 1);
    CHECK(connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0);
    cui_begin_frame(ui, 0.016f);   /* server writes a SNAP frame per connected adapter */
    cui_button(ui, "Save");
    cui_end_frame(ui);
    unsigned char head[9];
    CHECK(read_exact(fd, head, 9));
    uint32_t magic; memcpy(&magic, head, 4);
    CHECK(magic == CUI_A11Y_MAGIC);
    CHECK(head[4] == CUI_A11Y_SNAP);
    uint32_t len; memcpy(&len, head + 5, 4);
    CHECK(len >= 16);
    /* act on the button we just saw: a full ACT frame, magic | type | len | payload */
    unsigned char act[9 + 8 + 4 + 8 + 2];
    uint64_t id = 0;
    {
        static cui_semantic_node nodes[16];
        uint32_t count = cui_accessibility_tree(ui, nodes, 16);
        const cui_semantic_node *b = find(nodes, count, CUI_SEMANTIC_BUTTON, "Save");
        CHECK(b != NULL);
        if (b) id = b->id;
    }
    uint32_t amagic = CUI_A11Y_MAGIC; memcpy(act, &amagic, 4);
    act[4] = CUI_A11Y_ACT;
    uint32_t plen = 8 + 4 + 8 + 2; memcpy(act + 5, &plen, 4);
    memcpy(act + 9, &id, 8);
    uint32_t action = CUI_SEMANTIC_ACTIVATE; memcpy(act + 17, &action, 4);
    double value = 0; memcpy(act + 21, &value, 8);
    uint16_t tl = 0; memcpy(act + 29, &tl, 2);
    CHECK(send(fd, act, 31, 0) == 31);
    cui_begin_frame(ui, 0.016f);
    clicked = cui_button(ui, "Save");
    cui_end_frame(ui);
    cui_begin_frame(ui, 0.016f);   /* the queued act is polled here: the click lands */
    clicked = cui_button(ui, "Save");
    cui_end_frame(ui);
    CHECK(clicked);
    close(fd);
    unlink(path);
    cui_accessibility_serve(ui, NULL);
}

int main(void) {
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    cui_set_viewport(ui, 320, 240, 1);
    test_tree(ui);
    test_stable_ids(ui);
    test_test_id(ui);
    test_perform(ui);
    test_provider(ui);
    test_record(ui);
    test_serve(ui);
    cui_destroy(ui);
    cui_sw_destroy(sw);
    printf("%d accessibility checks, %d failed\n", checks, failed);
    return failed != 0;
}
