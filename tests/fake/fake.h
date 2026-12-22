/* A fake C library. It uses each convention from section 2 of the specification, counts
 * live objects, and can fail at a chosen call. */
#ifndef FAKE_H
#define FAKE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Accounting and fault injection. */
int  fk_live(void);             /* objects of every kind not yet released */
int  fk_errors(void);           /* double releases, moved state and other misuse seen */
void fk_fail_at(int nth);       /* the nth fallible call from now fails (1 = next); 0 = never */
int  fk_pending_failure(void);  /* nonzero if an injected failure has not fired yet */

enum { FK_OK = 0, FK_SMALL = 1, FK_ERR = -1 };

/* Opaque handle, status plus output. A failed open still writes a handle that needs closing
 * and carries the message, unless name is NULL. */
typedef struct fk_db fk_db;
int  fk_open(const char* name, fk_db** out);
void fk_close(fk_db* db);
const char* fk_errmsg(const fk_db* db); /* borrowed until the next call on db */
int  fk_poke(fk_db* db);                /* fallible; overwrites the message either way */
int  fk_count(fk_db* db, int n);        /* n, or negative on error */

/* Integer handles, -1 plus errno. */
int fk_fd_open(void);
int fk_fd_close(int fd); /* consumes fd even if it fails */

/* Error visible only in errno. */
long fk_parse(const char* text);

/* Reference counts. */
typedef struct fk_node fk_node;
fk_node* fk_node_create(void);
void     fk_node_retain(fk_node* n);
void     fk_node_release(fk_node* n);
fk_node* fk_node_child(fk_node* n); /* borrowed */
int      fk_node_refs(const fk_node* n);
int      fk_node_open(fk_node** out);

/* Caller-allocated and address-sensitive. */
typedef struct fk_state { struct fk_state* self; int config; } fk_state;
int  fk_state_init(fk_state* s);
void fk_state_init_void(fk_state* s);
void fk_state_end(fk_state* s);

/* Sized buffer: *len is capacity in, bytes needed or written out. After fk_set_growth(db, n)
 * the value grows by one byte after each of the next n calls. */
void fk_set_value(fk_db* db, const char* bytes, size_t len);
void fk_set_growth(fk_db* db, int n);
int  fk_get(fk_db* db, char* buf, size_t* len);

/* argc and argv. Returns the total length, or -1 if argv is not terminated. */
int fk_main(int argc, char** argv);

/* Callbacks. The context is first, in the middle and last. */
typedef int (*fk_visit_fn)(void* ud, const char* key);
int fk_foreach(fk_db* db, fk_visit_fn fn, void* ud); /* FK_ERR if fn returns nonzero */
typedef int (*fk_mid_fn)(int a, void* ud, int b);
int fk_mid(fk_mid_fn fn, void* ud);

/* Persistent callbacks. If the db is eager, fn also runs inside fk_listen. */
typedef void (*fk_event_fn)(int value, void* ud);
void fk_set_eager(fk_db* db, int eager);
int  fk_listen(fk_db* db, fk_event_fn fn, void* ud); /* id, or negative */
int  fk_unlisten(fk_db* db, int id);                 /* fallible; keeps fn on failure */
void fk_emit(fk_db* db, int value);

/* C owns the context if this succeeds. */
int fk_set_hook(fk_db* db, fk_event_fn fn, void* ud, void (*destroy)(void*));
void fk_run_hook(fk_db* db, int value);
/* C owns the context whatever happens. */
int fk_set_hook_always(fk_db* db, fk_event_fn fn, void* ud, void (*destroy)(void*));

/* One-shot. */
int  fk_async(fk_db* db, fk_event_fn fn, void* ud);
void fk_async_run(fk_db* db, int value);
void fk_async_cancel(fk_db* db, void (*cancel)(void*));

/* Sized struct, flags, variadic setter, global state. */
typedef struct fk_info { uint32_t cb; int value; void* reserved; } fk_info;
int fk_get_info(fk_info* info); /* FK_ERR unless cb == sizeof(fk_info) */
enum { FK_READ = 1, FK_WRITE = 2, FK_EXCL = 4 };
int fk_flags_ok(int flags);
enum fk_opt { FK_OPT_TIMEOUT = 1, FK_OPT_NAME = 2, FK_OPT_RATIO = 3 };
int fk_setopt(fk_db* db, enum fk_opt opt, ...);
long fk_timeout(const fk_db* db);
const char* fk_name(const fk_db* db);
double fk_ratio(const fk_db* db);
int  fk_global_init(void);
void fk_global_cleanup(void);
int  fk_global_state(void);

/* ABI checks made from C. */
size_t fk_sizeof_info(void);
size_t fk_offsetof_info_value(void);
int fk_call_visit(fk_visit_fn fn, void* ud, const char* key);

#ifdef __cplusplus
}
#endif
#endif
