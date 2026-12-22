#include "fake.h"
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int live, errors, countdown;

int fk_live(void) { return live; }
int fk_errors(void) { return errors; }
void fk_fail_at(int nth) { countdown = nth; }
int fk_pending_failure(void) { return countdown > 0; }
static int fails(void) { return countdown > 0 && --countdown == 0; }

#define MAX_LISTENERS 8
struct listener { fk_event_fn fn; void* ud; };
struct fk_db {
    char message[64];
    char* value;
    size_t value_len;
    int growth, eager;
    struct listener listeners[MAX_LISTENERS];
    struct listener hook, async;
    void (*hook_destroy)(void*);
    long timeout;
    const char* name;
    double ratio;
};

static void* make(size_t n) {
    void* p = calloc(1, n);
    if (!p) abort();
    ++live;
    return p;
}
static void drop(void* p) { free(p); --live; }

int fk_open(const char* name, fk_db** out) {
    if (!name) return FK_ERR;
    *out = make(sizeof **out);
    if (fails()) { strcpy((*out)->message, "cannot open"); return FK_ERR; }
    return FK_OK;
}
void fk_close(fk_db* db) {
    if (!db) { ++errors; return; }
    if (db->hook_destroy) db->hook_destroy(db->hook.ud);
    if (db->async.fn) ++errors; /* the owner should have cancelled */
    free(db->value);
    drop(db);
}
const char* fk_errmsg(const fk_db* db) { return db->message; }
int fk_poke(fk_db* db) {
    if (fails()) { strcpy(db->message, "poke failed"); return FK_ERR; }
    strcpy(db->message, "not an error");
    return FK_OK;
}
int fk_count(fk_db* db, int n) { return fk_poke(db) == FK_OK ? n : -7; }

static char fds[64];
int fk_fd_open(void) {
    if (fails()) { errno = EMFILE; return -1; }
    for (int i = 0; i < 64; ++i)
        if (!fds[i]) { fds[i] = 1; ++live; return i; }
    errno = EMFILE;
    return -1;
}
int fk_fd_close(int fd) {
    if (fd < 0 || fd >= 64 || !fds[fd]) { ++errors; errno = EBADF; return -1; }
    fds[fd] = 0;
    --live;
    if (fails()) { errno = EIO; return -1; }
    return 0;
}
long fk_parse(const char* text) { return strtol(text, NULL, 10); }

struct fk_node { int refs; fk_node* child; };
fk_node* fk_node_create(void) {
    if (fails()) return NULL;
    fk_node* n = make(sizeof *n);
    n->refs = 1;
    n->child = make(sizeof *n);
    n->child->refs = 1;
    return n;
}
void fk_node_retain(fk_node* n) { ++n->refs; }
void fk_node_release(fk_node* n) {
    if (!n || n->refs <= 0) { ++errors; return; }
    if (--n->refs) return;
    if (n->child) fk_node_release(n->child);
    drop(n);
}
fk_node* fk_node_child(fk_node* n) { return n->child; }
int fk_node_refs(const fk_node* n) { return n->refs; }
int fk_node_open(fk_node** out) { return (*out = fk_node_create()) ? FK_OK : FK_ERR; }

int fk_state_init(fk_state* s) {
    if (fails()) { s->config = -1; return FK_ERR; }
    fk_state_init_void(s);
    return FK_OK;
}
void fk_state_init_void(fk_state* s) { s->self = s; ++live; }
void fk_state_end(fk_state* s) {
    if (s->self != s) ++errors;
    s->self = NULL;
    --live;
}

void fk_set_value(fk_db* db, const char* bytes, size_t len) {
    free(db->value);
    db->value = malloc(len + 1);
    if (!db->value) abort();
    memcpy(db->value, bytes, len);
    db->value_len = len;
}
void fk_set_growth(fk_db* db, int n) { db->growth = n; }
int fk_get(fk_db* db, char* buf, size_t* len) {
    size_t have = db->value_len;
    int rc = FK_SMALL;
    if (fails()) { strcpy(db->message, "get failed"); return FK_ERR; }
    if (*len >= have) { if (have) memcpy(buf, db->value, have); rc = FK_OK; }
    *len = have;
    if (db->growth > 0) {
        --db->growth;
        db->value = realloc(db->value, have + 2);
        if (!db->value) abort();
        db->value[db->value_len++] = '+';
    }
    return rc;
}

int fk_main(int argc, char** argv) {
    int total = 0;
    for (int i = 0; i < argc; ++i) total += (int)strlen(argv[i]);
    return argv[argc] ? -1 : total;
}

int fk_foreach(fk_db* db, fk_visit_fn fn, void* ud) {
    static const char* const keys[] = {"alpha", "beta", "gamma"};
    for (int i = 0; i < 3; ++i)
        if (fn(ud, keys[i])) { strcpy(db->message, "stopped"); return FK_ERR; }
    return FK_OK;
}
int fk_mid(fk_mid_fn fn, void* ud) { return fn(10, ud, 3); }

void fk_set_eager(fk_db* db, int eager) { db->eager = eager; }
int fk_listen(fk_db* db, fk_event_fn fn, void* ud) {
    if (db->eager) fn(-1, ud);
    if (fails()) return -5;
    for (int i = 0; i < MAX_LISTENERS; ++i)
        if (!db->listeners[i].fn) {
            db->listeners[i].fn = fn;
            db->listeners[i].ud = ud;
            ++live;
            return i;
        }
    return -6;
}
int fk_unlisten(fk_db* db, int id) {
    if (fails()) return FK_ERR;
    if (id < 0 || id >= MAX_LISTENERS || !db->listeners[id].fn) { ++errors; return FK_ERR; }
    db->listeners[id].fn = NULL;
    --live;
    return FK_OK;
}
void fk_emit(fk_db* db, int value) {
    for (int i = 0; i < MAX_LISTENERS; ++i)
        if (db->listeners[i].fn) db->listeners[i].fn(value, db->listeners[i].ud);
}

int fk_set_hook(fk_db* db, fk_event_fn fn, void* ud, void (*destroy)(void*)) {
    if (fails()) return FK_ERR;
    if (db->hook_destroy) db->hook_destroy(db->hook.ud);
    db->hook.fn = fn;
    db->hook.ud = ud;
    db->hook_destroy = destroy;
    return FK_OK;
}
int fk_set_hook_always(fk_db* db, fk_event_fn fn, void* ud, void (*destroy)(void*)) {
    int rc = fk_set_hook(db, fn, ud, destroy);
    if (rc != FK_OK) destroy(ud);
    return rc;
}
void fk_run_hook(fk_db* db, int value) { if (db->hook.fn) db->hook.fn(value, db->hook.ud); }

int fk_async(fk_db* db, fk_event_fn fn, void* ud) {
    if (fails()) return FK_ERR;
    db->async.fn = fn;
    db->async.ud = ud;
    return FK_OK;
}
void fk_async_run(fk_db* db, int value) {
    struct listener l = db->async;
    db->async.fn = NULL;
    if (l.fn) l.fn(value, l.ud);
}
void fk_async_cancel(fk_db* db, void (*cancel)(void*)) {
    struct listener l = db->async;
    db->async.fn = NULL;
    if (l.fn) cancel(l.ud);
}

int fk_get_info(fk_info* info) {
    if (info->cb != sizeof *info || info->reserved) return FK_ERR;
    info->value = 42;
    return FK_OK;
}
int fk_flags_ok(int flags) { return (flags & FK_READ) && !(flags & FK_EXCL); }
int fk_setopt(fk_db* db, enum fk_opt opt, ...) {
    va_list ap;
    int rc = FK_OK;
    va_start(ap, opt);
    switch (opt) {
    case FK_OPT_TIMEOUT: db->timeout = va_arg(ap, long); break;
    case FK_OPT_NAME: db->name = va_arg(ap, const char*); break;
    case FK_OPT_RATIO: db->ratio = va_arg(ap, double); break;
    default: rc = FK_ERR;
    }
    va_end(ap);
    return rc;
}
long fk_timeout(const fk_db* db) { return db->timeout; }
const char* fk_name(const fk_db* db) { return db->name; }
double fk_ratio(const fk_db* db) { return db->ratio; }

static int global;
int fk_global_init(void) {
    if (fails()) return FK_ERR;
    if (global) ++errors;
    global = 1;
    return FK_OK;
}
void fk_global_cleanup(void) { if (!global) ++errors; global = 0; }
int fk_global_state(void) { return global; }

size_t fk_sizeof_info(void) { return sizeof(fk_info); }
size_t fk_offsetof_info_value(void) { return offsetof(fk_info, value); }
int fk_call_visit(fk_visit_fn fn, void* ud, const char* key) { return fn(ud, key); }
