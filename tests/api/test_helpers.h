/*
 * Shared test helpers for API tests.
 */
#ifndef TEST_HELPERS_H
#define TEST_HELPERS_H

#include "bt2_api.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Create a truncated/invalid index file set at the given base path.
   Writes 4 junk bytes to each of the 6 .bt2 files — enough for
   index_files_exist() to succeed but Ebwt loading to fail. */
static inline void create_truncated_index(const char *base) {
    char path[512];
    const char *suffixes[] = {
        ".1.bt2", ".2.bt2", ".3.bt2", ".4.bt2", ".rev.1.bt2", ".rev.2.bt2"
    };
    int i;
    for (i = 0; i < 6; i++) {
        snprintf(path, sizeof(path), "%s%s", base, suffixes[i]);
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        unsigned char junk[] = {0xDE, 0xAD, 0xBE, 0xEF};
        fwrite(junk, 1, sizeof(junk), f);
        fclose(f);
    }
}

static inline void remove_truncated_index(const char *base) {
    char path[512];
    const char *suffixes[] = {
        ".1.bt2", ".2.bt2", ".3.bt2", ".4.bt2", ".rev.1.bt2", ".rev.2.bt2"
    };
    int i;
    for (i = 0; i < 6; i++) {
        snprintf(path, sizeof(path), "%s%s", base, suffixes[i]);
        remove(path);
    }
}

/* Remove all 6 .bt2 index files at the given base path. */
static inline void cleanup_index(const char *base) {
    remove_truncated_index(base);  /* same suffixes */
}

static inline int file_exists(const char *path) {
    FILE *f = fopen(path, "r");
    if (f) { fclose(f); return 1; }
    return 0;
}

/* Exit code of a test that cannot run here; ctest reports it as skipped
   (SKIP_RETURN_CODE in tests/api/CMakeLists.txt), not as passed. */
#define TEST_SKIP 77

/* Whether this build can start threads: a WebAssembly build without
   pthreads cannot, and aligns at nthreads=1 only. */
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#define TEST_HAS_THREADS 0
#else
#define TEST_HAS_THREADS 1
#endif

/* Entries in a directory, not counting names that start with '.', or -1 if
   it can't be listed. */
static inline int count_dir_entries(const char *path) {
    DIR *d = opendir(path);
    if (d == NULL) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] != '.') n++;
    }
    closedir(d);
    return n;
}

/* Open file descriptors in this process (/dev/fd), or -1 where they can't
   be counted: in WebAssembly the /dev/fd the module can open is the host's,
   and elsewhere the count is used only once opening a file is seen to add
   one to it. */
static inline int count_open_fds(void) {
#ifdef __EMSCRIPTEN__
    return -1;
#else
    static int trusted = -1; /* whether opening a file adds one; -1 untried */
    if (trusted < 0) {
        int before = count_dir_entries("/dev/fd");
        FILE *f = fopen("/dev/null", "r");
        int during = f != NULL ? count_dir_entries("/dev/fd") : -1;
        if (f != NULL) fclose(f);
        trusted = before >= 0 && during == before + 1;
    }
    return trusted ? count_dir_entries("/dev/fd") : -1;
#endif
}

/* Start and join one thread, where there are threads: a runtime that starts
   a thread of its own with the first (ThreadSanitizer's background thread)
   has then started it, so a count taken after includes it. */
#if TEST_HAS_THREADS
#include <pthread.h>
static inline void *test_no_op(void *arg) { return arg; }
static inline void warm_up_threads(void) {
    pthread_t t;
    if (pthread_create(&t, NULL, test_no_op, NULL) == 0) pthread_join(t, NULL);
}
#else
static inline void warm_up_threads(void) {}
#endif

/* Threads in this process (/proc/self/task, Linux), or -1 where not
   counted. */
static inline int count_threads(void) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    return count_dir_entries("/proc/self/task");
#else
    return -1;
#endif
}

/* A thread can stay listed for a moment after its join returns, while the
   kernel finishes it, so a count taken just after a join can include it.
   A test counts threads before a run with count_threads_settled and after
   it with count_threads_back_to, and checks that the run left no more
   than there were: fewer is a thread that had not yet gone, more is a
   thread left running. */
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
#include <time.h>
#include <unistd.h>
static inline long test_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
#endif
/* Threads in this process once the count has held for 20 ms (waiting at
   most 200 ms), or -1 where not counted. */
static inline int count_threads_settled(void) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    int n = count_threads();
    long changed = test_now_ms(), until = changed + 200;
    while (test_now_ms() < until && test_now_ms() - changed < 20) {
        usleep(1000);
        int now = count_threads();
        if (now != n) {
            n = now;
            changed = test_now_ms();
        }
    }
    return n;
#else
    return -1;
#endif
}

/* Threads in this process once they number `want` or fewer, waiting at most
   100 ms (by the monotonic clock) for that, or -1 where not counted. A
   thread left running stays listed; a test that holds one
   (bt2_test_hold_worker_exit) holds it for longer than this waits. */
static inline int count_threads_back_to(int want) {
#if defined(__linux__) && !defined(__EMSCRIPTEN__)
    long until = test_now_ms() + 100;
    int n = count_threads();
    while (n > want && test_now_ms() < until) {
        usleep(1000);
        n = count_threads();
    }
    return n;
#else
    (void)want;
    return -1;
#endif
}

/* The line at *p, NUL-terminated in place (a CR before its newline cut
   too); *p moves past it. */
static inline char *test_next_line(char **p) {
    char *line = *p;
    while (**p && **p != '\n') (*p)++;
    if (**p) *(*p)++ = '\0';
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] == '\r') line[len - 1] = '\0';
    return line;
}

/* Read a FASTQ file's records into memory, as bt2_align_run takes them:
   parallel arrays of names (cut at the first space), sequences and
   qualities, pointing into one buffer (*backing_out). The caller frees the
   three arrays and the buffer. Returns 0, or -1 with a message on stderr
   if the file cannot be read. */
static inline int read_fastq(const char *path,
                             char ***names_out, char ***seqs_out, char ***quals_out,
                             size_t *n_out, char **backing_out) {
    *names_out = *seqs_out = *quals_out = NULL;
    *backing_out = NULL;
    *n_out = 0;
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "Cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return 0; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return -1; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    /* A record takes four lines (the last may lack its newline), so this
       many slots hold every record. */
    size_t n_lines = 0;
    for (size_t i = 0; i < rd; i++)
        if (buf[i] == '\n') n_lines++;
    size_t capacity = n_lines / 4 + 1;
    char **names = (char **)malloc(capacity * sizeof(char *));
    char **seqs  = (char **)malloc(capacity * sizeof(char *));
    char **quals = (char **)malloc(capacity * sizeof(char *));
    if (!names || !seqs || !quals) {
        free(buf); free(names); free(seqs); free(quals);
        return -1;
    }

    size_t n = 0;
    char *p = buf;
    while (*p == '@' && n < capacity) {
        p++;
        names[n] = test_next_line(&p);
        char *space = strchr(names[n], ' ');
        if (space) *space = '\0';
        seqs[n] = test_next_line(&p);
        test_next_line(&p); /* the + line */
        quals[n] = test_next_line(&p);
        n++;
    }

    *names_out = names;
    *seqs_out  = seqs;
    *quals_out = quals;
    *n_out = n;
    *backing_out = buf;
    return 0;
}

/* The SAM flag of a record that did not align. */
#define SAM_FLAG_UNMAPPED 0x4

/* Whether out has a mapped record for the read named name. */
static inline int aligned_by_name(const bt2_align_output_t *out, const char *name) {
    for (size_t i = 0; out != NULL && i < out->n_records; i++) {
        if (strcmp(out->qname[i], name) == 0 &&
            !(out->flag[i] & SAM_FLAG_UNMAPPED)) return 1;
    }
    return 0;
}

/* A failed check: print the printf-style message and count it in the
   test's own `static int g_failures`. */
#define CHECK_MSG(cond, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: " __VA_ARGS__); \
        fprintf(stderr, "\n"); \
        g_failures++; \
    } \
} while (0)

#endif /* TEST_HELPERS_H */
