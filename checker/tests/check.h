/* A minimal test harness: CHECK prints the failing line and counts it. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>

static int check_failed = 0;

#define CHECK(x) do { if(!(x)){ fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #x); check_failed++; } } while(0)
#define CHECK_DONE() (check_failed ? (fprintf(stderr, "%d checks failed\n", check_failed), 1) : 0)

#endif
