#ifndef BENCH_C_H
#define BENCH_C_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int bench_open(int* out);
int bench_close(int h);
int bench_status(int x);
typedef int (*bench_fn)(void* ud, int x);
int bench_each(bench_fn fn, void* ud, int n);
int bench_get(char* buf, size_t* len); /* 100 bytes; 1 = too small */
int bench_set(bench_fn fn, void* ud);
int bench_fire(int x);
#ifdef __cplusplus
}
#endif
#endif
