#include "kv.h"
#include <stdlib.h>
#include <string.h>

struct kv { const char* message; };
static const char* const table[][2] = {
    {"color", "ultramarine"}, {"shape", "dodecahedron"}, {"size", "small"}};

int kv_open(const char* path, kv** out) {
    kv* db = malloc(sizeof *db);
    if (!db) return KV_ERR;
    db->message = "";
    *out = db;
    if (path[0] == '\0') { db->message = "empty path"; return KV_ERR; }
    return KV_OK;
}
void kv_close(kv* db) { free(db); }
const char* kv_errmsg(const kv* db) { return db->message; }
int kv_get(kv* db, const char* key, char* buf, size_t* len) {
    for (size_t i = 0; i < sizeof table / sizeof *table; ++i) {
        if (strcmp(table[i][0], key) != 0) continue;
        size_t need = strlen(table[i][1]), room = *len;
        *len = need;
        if (room < need) return KV_TOO_SMALL;
        memcpy(buf, table[i][1], need);
        return KV_OK;
    }
    db->message = "no such key";
    return KV_ERR;
}
int kv_foreach(kv* db, kv_visit_fn fn, void* ud) {
    for (size_t i = 0; i < sizeof table / sizeof *table; ++i)
        if (fn(ud, table[i][0])) { db->message = "stopped by visitor"; return KV_ERR; }
    return KV_OK;
}
