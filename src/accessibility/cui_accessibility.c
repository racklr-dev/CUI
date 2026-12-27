/* The semantic registry: what every built-in records, what an adapter reads.
 *
 * One flat array per frame, reset at cui_begin_frame and filled as components
 * build. cui_end_frame fills each node's bounds from the frame's layout, then
 * hands the whole tree to the host provider and to any connected socket
 * adapter. Actions arrive as pending requests in a small ring; a component
 * polls its own id with cui__sem_poll and runs its normal click, focus or
 * text handler, so a semantic activate behaves like the real thing. A
 * disabled widget is rejected by cui_accessibility_perform before it queues, as
 * a disabled click is.
 *
 * Built behind CUI_ACCESSIBILITY; with the option off this file is not
 * compiled and no component records anything. */
#include "../cui_internal.h"
#include "cui/cui_accessibility.h"
#include <unistd.h>
#include "cui_a11y_wire.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

/* ---- pending actions: a small ring, drained by the component that owns id ---- */
typedef struct { uint64_t id; cui_id widget; cui_semantic_action action; char text[64]; double value; } cui__sem_act;
#define CUI_SEM_ACTS 16
static cui__sem_act sem_acts[CUI_SEM_ACTS];
int g_dbg_sid0 = -1;
int g_dbg_poll_hit = -1;
int g_dbg_poll_widget = -1;
#define EXPORT(name) __attribute__((export_name(#name)))
EXPORT(web_dbg_poll) int web_dbg_poll(void){ return g_dbg_poll_widget; }
int g_dbg_perform_widget = -1;
EXPORT(web_dbg_perform) int web_dbg_perform(void){ return g_dbg_perform_widget; }
static int sem_act_n, sem_act_head;

void cui__sem_destroy(cui_ctx *ui) {
    cui__free(ui, ui->sem);
    cui__free(ui, ui->sem_ids);
    cui__free(ui, ui->sem_wire);
    free(ui->sem_serve_path);
    ui->sem_serve_path = NULL;
    if (ui->sem_listen >= 0) { close(ui->sem_listen); ui->sem_listen = -1; }
    for (int i = 0; i < ui->sem_clients; i++) close(ui->sem_cli[i]);
    ui->sem_clients = 0;
}

void cui__sem_begin_frame(cui_ctx *ui) {
    ui->sem_count = 0;
    ui->sem_test_id = NULL;
}

/* Record one node. The semantic id is the component's cui_id mixed with its
 * test_id, so the same widget keeps the same id frame after frame. */
void cui__sem_record(cui_ctx *ui, cui_id widget, cui_semantic_role role, const char *name, uint8_t state, const char *test_id) {
    if (ui->sem_count == ui->sem_cap) {
        ui->sem_cap = ui->sem_cap ? ui->sem_cap * 2 : 32;
        ui->sem = cui__realloc(ui, ui->sem, (size_t)ui->sem_cap * sizeof *ui->sem);
        ui->sem_ids = cui__realloc(ui, ui->sem_ids, (size_t)ui->sem_cap * sizeof *ui->sem_ids);
    }
    const char *tid = ui->sem_test_id ? ui->sem_test_id : test_id;
    uint64_t sid = (uint64_t)(uint32_t)widget;
    if (tid) sid = sid * 0x9E3779B97F4A7C15ull ^ (uint64_t)cui__hash_str(tid, 0x517CC1B7u);
    cui_semantic_node *n = &ui->sem[ui->sem_count];
    n->id = sid;
    n->parent = 0;
    n->role = role;
    n->state = state;
    n->bounds[0] = n->bounds[1] = n->bounds[2] = n->bounds[3] = 0;
    n->name = name;
    n->value = NULL;
    n->test_id = tid;
    ui->sem_ids[ui->sem_count] = widget; g_dbg_sid0 = (int)widget;
    ui->sem_count++;
    ui->sem_test_id = NULL;   /* one shot, like a tooltip */
}

/* Take the pending action for widget, if any. Returns the action, or -1. */
int g_dbg_poll_called = 0; int g_dbg_poll_arg = -1;
EXPORT(web_dbg_pollarg) int web_dbg_pollarg(void){ return g_dbg_poll_arg; }
EXPORT(web_dbg_sid0) int web_dbg_sid0(void){ return g_dbg_sid0; }
int g_dbg_screen = -99;
EXPORT(web_dbg_screen) int web_dbg_screen(void){ return g_dbg_screen; }
EXPORT(web_dbg_pollhit) int web_dbg_pollhit(void){ return g_dbg_poll_hit; }
int cui__sem_poll(cui_ctx *ui, cui_id widget, const char **text, double *value) {
    (void)ui; g_dbg_poll_called++; g_dbg_poll_arg = (int)widget;
    for (int i = 0; i < sem_act_n; i++) {
        int k = (sem_act_head + i) % CUI_SEM_ACTS;
        if (sem_acts[k].widget == widget) { g_dbg_poll_hit = k;
            if (text) *text = sem_acts[k].text;
            if (value) *value = sem_acts[k].value;
            int act = sem_acts[k].action;
            sem_acts[k].widget = 0;
            sem_acts[k].id = 0;
            if (sem_act_head == k) sem_act_head = (sem_act_head + 1) % CUI_SEM_ACTS;
            sem_act_n--;
            return act;
        }
    }
    return -1;
}

bool cui_accessibility_perform(cui_ctx *ui, const cui_semantic_request *request) {
    if (!request) return false;
    for (int i = 0; i < ui->sem_count; i++) {
        if (ui->sem[i].id != request->id) continue;
        if (!(ui->sem[i].state & CUI_SEM_ENABLED)) return false;   /* a disabled click does nothing */
        if (sem_act_n == CUI_SEM_ACTS) { sem_acts[sem_act_head].widget = 0; sem_act_head = (sem_act_head + 1) % CUI_SEM_ACTS; sem_act_n--; }
        cui__sem_act *a = &sem_acts[(sem_act_head + sem_act_n) % CUI_SEM_ACTS];
        a->id = request->id;
        a->widget = ui->sem_ids[i]; g_dbg_perform_widget = (int)ui->sem_ids[i];
        a->action = request->action;
        a->value = request->value;
        snprintf(a->text, sizeof a->text, "%s", request->text ? request->text : "");
        sem_act_n++;
        if (ui->sem_provider_set && ui->sem_provider.perform)
            ui->sem_provider.perform(ui->sem_provider.user, request);
        return true;
    }
    return false;
}

uint32_t cui_accessibility_tree(cui_ctx *ui, cui_semantic_node *out, uint32_t cap) {
    uint32_t n = (uint32_t)CUI_MIN(ui->sem_count, (int)cap);
    if (n) memcpy(out, ui->sem, (size_t)n * sizeof *out);
    return n;
}

void cui_set_accessibility_provider(cui_ctx *ui, const cui_accessibility_provider *p) {
    if (!p) { ui->sem_provider_set = false; return; }
    ui->sem_provider = *p;
    ui->sem_provider_set = true;
}

void cui_semantics_test_id(cui_ctx *ui, const char *test_id) { ui->sem_test_id = test_id; }

void cui_semantics_record(cui_ctx *ui, cui_id id, cui_semantic_role role, const char *name, uint8_t state, const char *test_id) {
    cui__sem_record(ui, id, role, name, state, test_id);
}

/* ---- the socket server: the app side of the adapter protocol ---- */
#define CUI_SEM_CLIENTS 4

void cui_accessibility_serve(cui_ctx *ui, const char *socket_path) {
    if (ui->sem_listen >= 0) { close(ui->sem_listen); ui->sem_listen = -1; }
    for (int i = 0; i < ui->sem_clients; i++) close(ui->sem_cli[i]);
    ui->sem_clients = 0;
    free(ui->sem_serve_path);
    ui->sem_serve_path = NULL;
    if ((!socket_path || !*socket_path) && (socket_path = getenv("CUI_ACCESSIBILITY_SOCKET"))) { /* env fallback */ }
    if (!socket_path || !*socket_path) return;
    ui->sem_serve_path = strdup(socket_path);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", socket_path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return;
    unlink(socket_path);
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0) { close(fd); return; }
    if (listen(fd, 2) < 0) { close(fd); return; }
    fcntl(fd, F_SETFL, O_NONBLOCK);
    ui->sem_listen = fd;
}

/* one snapshot frame into the wire buffer; returns its length */
static size_t cui__sem_snap_frame(cui_ctx *ui) {
    size_t cap = 64;   /* header + count, then each node exactly */
    for (int i = 0; i < ui->sem_count; i++) {
        cui_semantic_node *n = &ui->sem[i];
        cap += 8 + 8 + 4 + 1 + 16 + 6;
        if (n->name) cap += strlen(n->name);
        if (n->value) cap += strlen(n->value);
        if (n->test_id) cap += strlen(n->test_id);
    }
    if (ui->sem_wire_cap < cap) { ui->sem_wire_cap = cap; ui->sem_wire = cui__realloc(ui, ui->sem_wire, cap); }
    unsigned char *b = (unsigned char *)ui->sem_wire;
    size_t o = 0;
    #define PUT(t, v) do { t _v = (v); memcpy(b + o, &_v, sizeof _v); o += sizeof _v; } while (0)
    PUT(uint32_t, CUI_A11Y_MAGIC);
    PUT(uint8_t, CUI_A11Y_SNAP);
    size_t len_at = o; PUT(uint32_t, 0);
    size_t body = o;
    PUT(uint32_t, (uint32_t)ui->sem_count);
    for (int i = 0; i < ui->sem_count; i++) {
        cui_semantic_node *n = &ui->sem[i];
        PUT(uint64_t, n->id);
        PUT(uint64_t, n->parent);
        PUT(uint32_t, (uint32_t)n->role);
        PUT(uint8_t, n->state);
        for (int k = 0; k < 4; k++) PUT(float, n->bounds[k]);
        const char *s[3] = { n->name, n->value, n->test_id };
        for (int k = 0; k < 3; k++) {
            uint16_t l = s[k] ? (uint16_t)strlen(s[k]) : 0;
            PUT(uint16_t, l);
            if (l) { memcpy(b + o, s[k], l); o += l; }
        }
    }
    uint32_t plen = (uint32_t)(o - body);
    memcpy(b + len_at, &plen, 4);
    #undef PUT
    return o;
}

/* read action frames from one client; queue what they carry */
static void cui__sem_read_client(cui_ctx *ui, int fd) {
    unsigned char buf[512];
    for (;;) {
        ssize_t got = recv(fd, buf, sizeof buf, MSG_DONTWAIT);
        if (got <= 0) break;
        size_t o = 0;
        while (o + 9 <= (size_t)got) {
            uint32_t magic; uint8_t type; uint32_t plen;
            memcpy(&magic, buf + o, 4); o += 4;
            type = buf[o]; o += 1;
            memcpy(&plen, buf + o, 4); o += 4;
            if (magic != CUI_A11Y_MAGIC || type != CUI_A11Y_ACT || o + plen > (size_t)got) break;
            if (plen >= 8 + 4 + 8 + 2) {
                uint64_t id; uint32_t action; double value; uint16_t tl;
                memcpy(&id, buf + o, 8);
                memcpy(&action, buf + o + 8, 4);
                memcpy(&value, buf + o + 12, 8);
                memcpy(&tl, buf + o + 20, 2);
                char text[64];
                size_t tn = tl < sizeof text - 1 ? tl : (uint16_t)(sizeof text - 1);
                memcpy(text, buf + o + 22, tn);
                text[tn] = 0;
                cui_semantic_request req = { id, (cui_semantic_action)action, text, value };
                cui_accessibility_perform(ui, &req);
            }
            o += plen;
        }
    }
}

void cui__sem_end_frame(cui_ctx *ui) {
    /* bounds from the frame's layout, then the tree out */
    for (int i = 0; i < ui->sem_count; i++) {
        cui_rect r = cui_get_rect(ui, ui->sem_ids[i]);
        ui->sem[i].bounds[0] = r.x; ui->sem[i].bounds[1] = r.y;
        ui->sem[i].bounds[2] = r.w; ui->sem[i].bounds[3] = r.h;
    }
    if (ui->sem_provider_set && ui->sem_provider.tree)
        ui->sem_provider.tree(ui->sem_provider.user, ui->sem, (uint32_t)ui->sem_count);
    if (ui->sem_listen < 0) return;
    int fd = accept(ui->sem_listen, NULL, NULL);
    if (fd >= 0) {
        fcntl(fd, F_SETFL, O_NONBLOCK);
        if (ui->sem_clients < CUI_SEM_CLIENTS) ui->sem_cli[ui->sem_clients++] = fd;
        else close(fd);
    }
    size_t n = cui__sem_snap_frame(ui);
    for (int i = ui->sem_clients - 1; i >= 0; i--) {
        ssize_t put = send(ui->sem_cli[i], ui->sem_wire, n, MSG_NOSIGNAL);
        if (put <= 0) { close(ui->sem_cli[i]); ui->sem_cli[i] = ui->sem_cli[--ui->sem_clients]; }
        else cui__sem_read_client(ui, ui->sem_cli[i]);
    }
}
