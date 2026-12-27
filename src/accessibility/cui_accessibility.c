/* The semantic registry: what every built-in records, what an adapter reads.
 *
 * One flat array per frame, reset at cui_begin_frame and filled as components
 * build. cui_end_frame fills each node's bounds from the frame's layout, then
 * hands the whole tree to the host provider and to any connected socket
 * adapter. Actions arrive as pending requests in a small per-context ring; a
 * component polls its own id with cui__sem_poll and runs its normal click,
 * focus or text handler, so a semantic activate behaves like the real thing. A
 * disabled widget is rejected by cui_accessibility_perform before it queues, as
 * a disabled click is.
 *
 * Built behind CUI_ACCESSIBILITY; with the option off this file is not
 * compiled and no component records anything. */
#include "../cui_internal.h"
#include "cui/cui_accessibility.h"

#ifdef CUI_ACCESSIBILITY

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "cui_a11y_wire.h"

/* ---- pending actions: a per-context ring, drained by the component that owns id ---- */
#define CUI_SEM_ACTS 16

int g_dbg_sid0 = -1;
int g_dbg_poll_hit = -1;
int g_dbg_poll_widget = -1;
#define EXPORT(name) __attribute__((export_name(#name)))
EXPORT(web_dbg_poll) int web_dbg_poll(void){ return g_dbg_poll_widget; }
int g_dbg_perform_widget = -1;
EXPORT(web_dbg_perform) int web_dbg_perform(void){ return g_dbg_perform_widget; }
int g_dbg_poll_called = 0; int g_dbg_poll_arg = -1;
EXPORT(web_dbg_pollarg) int web_dbg_pollarg(void){ return g_dbg_poll_arg; }
EXPORT(web_dbg_sid0) int web_dbg_sid0(void){ return g_dbg_sid0; }
int g_dbg_screen = -99;
EXPORT(web_dbg_screen) int web_dbg_screen(void){ return g_dbg_screen; }
EXPORT(web_dbg_pollhit) int web_dbg_pollhit(void){ return g_dbg_poll_hit; }

void cui__sem_destroy(cui_ctx *ui) {
    cui__free(ui, ui->sem);
    cui__free(ui, ui->sem_ids);
    cui__free(ui, ui->sem_wire);
    free(ui->sem_serve_path);
    ui->sem_serve_path = NULL;
    if (ui->sem_listen >= 0) { close(ui->sem_listen); ui->sem_listen = -1; }
    for (int i = 0; i < ui->sem_clients; i++) {
        close(ui->sem_cli[i].fd);
        cui__free(ui, ui->sem_cli[i].rx);
        cui__free(ui, ui->sem_cli[i].tx);
    }
    ui->sem_clients = 0;
    for (int i = 0; i < CUI_SEM_ACTS; i++) { free(ui->sem_acts[i].text); ui->sem_acts[i].text = NULL; }
    ui->sem_act_n = 0; ui->sem_act_head = 0;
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

/* Take the pending action for widget, if any. Returns the action bitmask, or -1. */
int cui__sem_poll(cui_ctx *ui, cui_id widget, const char **text, double *value) {
    g_dbg_poll_called++; g_dbg_poll_arg = (int)widget;
    for (int i = 0; i < ui->sem_act_n; i++) {
        int k = (ui->sem_act_head + i) % CUI_SEM_ACTS;
        if (ui->sem_acts[k].widget == widget) { g_dbg_poll_hit = k;
            if (text) *text = ui->sem_acts[k].text;
            if (value) *value = ui->sem_acts[k].value;
            int act = ui->sem_acts[k].action;
            /* remove the slot, keeping the queue contiguous so later entries stay reachable */
            for (int j = k; j < ui->sem_act_head + ui->sem_act_n - 1; j++)
                ui->sem_acts[j % CUI_SEM_ACTS] = ui->sem_acts[(j + 1) % CUI_SEM_ACTS];
            ui->sem_act_n--;
            ui->sem_acts[(ui->sem_act_head + ui->sem_act_n) % CUI_SEM_ACTS].text = NULL;   /* the vacated slot must not hold a stale pointer */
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
        uint32_t act = (uint32_t)request->action;
        /* FOCUS routes through the normal focus mechanism; it is not a queued consumer action */
        if (act & CUI_SEMANTIC_FOCUS) ui->focus = ui->sem_ids[i];
        uint32_t rest = act & ~((uint32_t)CUI_SEMANTIC_FOCUS);
        if (rest) {
            if (ui->sem_act_n == CUI_SEM_ACTS) {   /* ring full: drop the oldest */
                free(ui->sem_acts[ui->sem_act_head].text);
                ui->sem_acts[ui->sem_act_head].text = NULL;
                ui->sem_act_head = (ui->sem_act_head + 1) % CUI_SEM_ACTS;
                ui->sem_act_n--;
            }
            cui__sem_act *a = &ui->sem_acts[(ui->sem_act_head + ui->sem_act_n) % CUI_SEM_ACTS];
            free(a->text);
            a->id = request->id;
            a->widget = ui->sem_ids[i]; g_dbg_perform_widget = (int)ui->sem_ids[i];
            a->action = (int)rest;
            a->value = request->value;
            a->text = request->text ? strdup(request->text) : strdup("");
            ui->sem_act_n++;
        }
        cui__wakeup_after(ui, 0.0f);   /* a queued action must run without unrelated input */
        if (ui->sem_provider_set && ui->sem_provider.perform)
            ui->sem_provider.perform(ui->sem_provider.user, request);
        return true;
    }
    return false;
}

uint32_t cui_accessibility_tree(cui_ctx *ui, cui_semantic_node *out, uint32_t cap) {
    /* compare in the unsigned domain: cap is never negative and must not narrow to int */
    uint32_t n = ui->sem_count < (int)cap ? (uint32_t)ui->sem_count : cap;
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
#define CUI_SEM_RX_BUDGET 4096   /* bytes read per client per frame */
#define CUI_SEM_ACT_BUDGET 32    /* actions queued per client per frame */

void cui_accessibility_serve(cui_ctx *ui, const char *socket_path) {
    if (ui->sem_listen >= 0) { close(ui->sem_listen); ui->sem_listen = -1; }
    for (int i = 0; i < ui->sem_clients; i++) {
        close(ui->sem_cli[i].fd);
        cui__free(ui, ui->sem_cli[i].rx); ui->sem_cli[i].rx = NULL; ui->sem_cli[i].rx_n = ui->sem_cli[i].rx_cap = 0;
        cui__free(ui, ui->sem_cli[i].tx); ui->sem_cli[i].tx = NULL; ui->sem_cli[i].tx_n = ui->sem_cli[i].tx_off = 0;
    }
    ui->sem_clients = 0;
    free(ui->sem_serve_path);
    ui->sem_serve_path = NULL;
    if (!socket_path || !*socket_path) return;   /* an explicit stop stays a stop */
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

/* Start service from CUI_ACCESSIBILITY_SOCKET when set; a distinct startup path so
 * an explicit serve(NULL) stop is not overridden by the environment. */
void cui_accessibility_serve_from_env(cui_ctx *ui) {
    const char *p = getenv("CUI_ACCESSIBILITY_SOCKET");
    if (p && *p) cui_accessibility_serve(ui, p);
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

/* Queue one decoded ACT frame's payload. Returns false when the frame is malformed. */
static bool cui__sem_queue_frame(cui_ctx *ui, const unsigned char *p, uint32_t plen) {
    if (plen < 8 + 4 + 8 + 2) return false;
    uint64_t id; uint32_t action; double value; uint16_t tl;
    memcpy(&id, p, 8);
    memcpy(&action, p + 8, 4);
    memcpy(&value, p + 12, 8);
    memcpy(&tl, p + 20, 2);
    /* the declared text must fit inside the payload after the 22-byte header */
    if ((uint32_t)tl > plen - 22) return false;
    char *text = (char *)malloc((size_t)tl + 1);
    if (!text) return false;
    memcpy(text, p + 22, tl);
    text[tl] = 0;
    cui_semantic_request req = { id, (cui_semantic_action)action, text, value };
    bool ok = cui_accessibility_perform(ui, &req);
    free(text);
    return ok;
}

/* read action frames from one client into its receive buffer; queue complete frames,
 * retain an incomplete suffix, and bound the work done per frame */
static void cui__sem_read_client(cui_ctx *ui, cui__sem_client *c) {
    unsigned char buf[512];
    int budget = CUI_SEM_RX_BUDGET;
    int acts = 0;
    bool more = false;
    for (;;) {
        if (budget <= 0) { more = true; break; }
        size_t want = (size_t)budget < sizeof buf ? (size_t)budget : sizeof buf;
        ssize_t got = recv(c->fd, buf, want, MSG_DONTWAIT);
        if (got < 0) break;
        if (got == 0) break;
        budget -= (int)got;
        /* append to the per-client buffer so a frame split across reads is reassembled */
        if (c->rx_n + (size_t)got > c->rx_cap) {
            c->rx_cap = c->rx_cap ? c->rx_cap * 2 : 512;
            while (c->rx_cap < c->rx_n + (size_t)got) c->rx_cap *= 2;
            c->rx = cui__realloc(ui, c->rx, c->rx_cap);
        }
        memcpy(c->rx + c->rx_n, buf, (size_t)got);
        c->rx_n += (size_t)got;
        /* parse only complete frames; keep an incomplete tail */
        size_t o = 0;
        while (o + 9 <= c->rx_n) {
            uint32_t magic; uint8_t type; uint32_t plen;
            memcpy(&magic, c->rx + o, 4);
            type = c->rx[o + 4];
            memcpy(&plen, c->rx + o + 5, 4);
            if (magic != CUI_A11Y_MAGIC || type != CUI_A11Y_ACT) { o = c->rx_n; break; }   /* not ours: drop */
            if (plen > 0x100000) { o = c->rx_n; break; }   /* absurd: resync */
            if (o + 9 + plen > c->rx_n) break;   /* incomplete: retain the suffix */
            if (acts < CUI_SEM_ACT_BUDGET) { cui__sem_queue_frame(ui, c->rx + o + 9, plen); acts++; }
            else more = true;
            o += 9 + plen;
        }
        if (o) { memmove(c->rx, c->rx + o, c->rx_n - o); c->rx_n -= o; }
        if (got < (ssize_t)want) break;   /* drained what was available */
    }
    if (more) cui__wakeup_after(ui, 0.0f);   /* unread data remains: continue on a later frame */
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
        if (ui->sem_clients < CUI_SEM_CLIENTS) {
            cui__sem_client *c = &ui->sem_cli[ui->sem_clients++];
            c->fd = fd; c->rx = NULL; c->rx_n = c->rx_cap = 0; c->tx = NULL; c->tx_n = c->tx_off = 0;
        } else close(fd);
    }
    size_t n = cui__sem_snap_frame(ui);
    for (int i = ui->sem_clients - 1; i >= 0; i--) {
        cui__sem_client *c = &ui->sem_cli[i];
        /* send the pending frame first; only start a new snapshot when it is complete */
        if (c->tx_n == 0) {
            if (c->tx_cap < n) { c->tx_cap = n; c->tx = cui__realloc(ui, c->tx, n); }
            memcpy(c->tx, ui->sem_wire, n);
            c->tx_n = n; c->tx_off = 0;
        }
        while (c->tx_off < c->tx_n) {
            ssize_t put = send(c->fd, c->tx + c->tx_off, c->tx_n - c->tx_off, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (put > 0) { c->tx_off += (size_t)put; continue; }
            if (put < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;   /* resume next frame */
            close(c->fd); cui__free(ui, c->rx); cui__free(ui, c->tx);
            ui->sem_cli[i] = ui->sem_cli[--ui->sem_clients];
            break;
        }
        if (c->tx_off >= c->tx_n) { c->tx_n = 0; c->tx_off = 0; }   /* frame done; next frame appends */
        cui__sem_read_client(ui, c);
    }
    /* serve while the app is idle: a bounded polling wakeup keeps the socket serviced */
    cui__wakeup_after(ui, 0.05f);
}

#endif /* CUI_ACCESSIBILITY */
