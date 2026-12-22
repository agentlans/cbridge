#include "bench_c.h"
#include <string.h>
static int next;
static bench_fn saved;
static void* saved_ud;
int bench_open(int* out) { *out = ++next & 0xffff; return 0; }
int bench_close(int h) { return h < 0; }
int bench_status(int x) { return x < 0; }
int bench_each(bench_fn fn, void* ud, int n) {
    int sum = 0;
    for (int i = 0; i < n; ++i) sum += fn(ud, i);
    return sum;
}
int bench_get(char* buf, size_t* len) {
    size_t have = *len;
    *len = 100;
    if (have < 100) return 1;
    memset(buf, 'x', 100);
    return 0;
}
int bench_set(bench_fn fn, void* ud) { saved = fn; saved_ud = ud; return 0; }
int bench_fire(int x) { return saved(saved_ud, x); }
