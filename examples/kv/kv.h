/* The hypothetical C library of section 13. */
#ifndef KV_H
#define KV_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct kv kv;
enum { KV_OK = 0, KV_TOO_SMALL = 1, KV_ERR = -1 };
typedef int (*kv_visit_fn)(void* ud, const char* key); /* nonzero stops */

int  kv_open(const char* path, kv** out);   /* may write a handle on failure */
void kv_close(kv* db);
const char* kv_errmsg(const kv* db);
/* len: capacity in; required size (KV_TOO_SMALL) or bytes written out */
int  kv_get(kv* db, const char* key, char* buf, size_t* len);
/* returns KV_ERR if the visitor stops early */
int  kv_foreach(kv* db, kv_visit_fn fn, void* ud);
#ifdef __cplusplus
}
#endif
#endif
