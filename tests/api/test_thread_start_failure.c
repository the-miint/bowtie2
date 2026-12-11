/*
 * A thread bowtie2 cannot start (pthread_create refuses it, as WebAssembly's
 * does once a fixed pool of Workers is used up) fails the run with an error
 * naming that thread, leaves no thread of the run behind, and leaves the
 * context usable. For each thread a run starts:
 *
 *   - Alignment at nthreads=3 starts the output writer, the read-ahead
 *     reader and three workers, in that order. On reads held in memory
 *     (bt2_align_run) the test fails the writer's start, the reader's, the
 *     first worker's, and the third worker's, with the first two running
 *     (each is held as it ends, so it still is when the third fails); from
 *     the reads' file (bt2_align_run_files), the second worker's. The run
 *     must return BT2_ERR_INTERNAL with no output and an error naming the
 *     thread; from the file, bowtie2's message must reach log_fn too.
 *   - The index builder at nthreads=3 starts a pool of two threads. The
 *     test fails the second, with the first running. The run must return
 *     BT2_ERR_INTERNAL with an error naming the thread, and bowtie2's
 *     message must reach log_fn.
 *
 * Where threads are counted (Linux), each failed run must leave as many as
 * there were before it (counted once a first thread has come and gone: a
 * sanitizer's own thread starts with the first). The same context then
 * runs again with no start failing, and succeeds: an alignment makes as
 * many records as the run before the failures did.
 *
 * Starts fail through the test builds' hook (bt2_test_hooks.h). Run from
 * PROJECT_SOURCE_DIR, where the example index and reads live.
 */
#include "bt2_api.h"
#include "bt2_test_hooks.h"
#include "test_helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INDEX "example/index/lambda_virus"
#define READS "example/reads/reads_1.fq"
#define REF   "example/reference/lambda_virus.fa"
#define BUILT TEST_SCRATCH_DIR "/thread_start_failure"
/* How long each alignment worker is held as it ends */
#define HOLD_MS 200
/* The reads aligned: the first of READS */
#define N_READS 2000

static int g_failures = 0;

/* READS's first N_READS records, as bt2_align_run takes them. */
static char *g_names[N_READS], *g_seqs[N_READS], *g_quals[N_READS];
static size_t g_n_reads;

static int read_reads(void) {
    FILE *f = fopen(READS, "r");
    if (f == NULL) return 0;
    char lines[4][1024];
    while (g_n_reads < N_READS) {
        int i;
        for (i = 0; i < 4 && fgets(lines[i], sizeof(lines[i]), f) != NULL; i++) {
            lines[i][strcspn(lines[i], "\r\n")] = '\0';
        }
        if (i < 4) break;
        g_names[g_n_reads] = strdup(lines[0] + 1);
        g_seqs[g_n_reads] = strdup(lines[1]);
        g_quals[g_n_reads] = strdup(lines[3]);
        g_n_reads++;
    }
    fclose(f);
    return g_n_reads == N_READS;
}

static void free_reads(void) {
    for (size_t i = 0; i < g_n_reads; i++) {
        free(g_names[i]);
        free(g_seqs[i]);
        free(g_quals[i]);
    }
}

/* Whether log_fn got a line holding g_want (bowtie2's message). */
static const char *g_want;
static int g_saw;

static void log_fn(void *user_data, int level, const char *msg) {
    (void)user_data;
    (void)level;
    if (g_want != NULL && strstr(msg, g_want) != NULL) g_saw = 1;
}

/* Align at three threads, on READS's first N_READS reads held in memory
   or (files) on READS itself, with the `kind` start numbered `k` failing
   (k = 0: none), and check what came of it: `want` is the start the error
   names, or NULL for a run that must succeed. Returns the records a run
   that succeeded made. */
static size_t align(bt2_align_ctx_t *ctx, int files, int kind, int k,
                    const char *want) {
    const char *from = files ? "the file" : "memory";
    const char *what = want != NULL ? want : "no failure";
    int before = count_threads();
    g_want = want;
    g_saw = 0;
    bt2_test_fail_thread_start(kind, k);
    bt2_align_output_t *out = NULL;
    int rc;
    if (files) {
        const char *mate1[] = { READS };
        rc = bt2_align_run_files(ctx, mate1, 1, NULL, 0, &out, NULL);
    } else {
        bt2_input_t input;
        bt2_input_init(&input);
        input.names = (const char **)g_names;
        input.seqs = (const char **)g_seqs;
        input.quals = (const char **)g_quals;
        input.n_reads = g_n_reads;
        rc = bt2_align_run(ctx, &input, &out, NULL);
    }
    bt2_test_fail_thread_start(kind, 0);
    int after = count_threads_back_to(before);

    size_t records = 0;
    if (want == NULL) {
        CHECK_MSG(rc == BT2_OK, "[from %s, %s] run returned %s: %s", from,
                  what, bt2_strerror(rc), bt2_align_last_error(ctx));
        CHECK_MSG(out != NULL && out->n_records > 0, "[from %s, %s] no "
                  "records", from, what);
        if (out != NULL) records = out->n_records;
    } else {
        const char *error = bt2_align_last_error(ctx);
        CHECK_MSG(rc == BT2_ERR_INTERNAL, "[from %s, %s] run returned %s, "
                  "not BT2_ERR_INTERNAL", from, what, bt2_strerror(rc));
        CHECK_MSG(out == NULL, "[from %s, %s] the run failed but set an "
                  "output", from, what);
        CHECK_MSG(error != NULL && strstr(error, want) != NULL, "[from %s, "
                  "%s] the error does not name the start: \"%s\"", from, what,
                  error != NULL ? error : "(none)");
        if (files) {
            CHECK_MSG(g_saw, "[from %s, %s] log_fn never got it", from, what);
        }
    }
    CHECK_MSG(before < 0 || after == before, "[from %s, %s] %d threads "
              "before the run, %d after", from, what, before, after);
    printf("test_thread_start_failure[align from %s, %s]: %s; threads %d, "
           "then %d\n", from, what, bt2_strerror(rc), before, after);
    bt2_align_output_free(out);
    return records;
}

/* A run with no start failing, after the failures: it must make as many
   records as `first`, the run before them. */
static void align_again(bt2_align_ctx_t *ctx, int files, size_t first) {
    size_t again = align(ctx, files, BT2_TEST_THREAD_WORKER, 0, NULL);
    CHECK_MSG(again == first, "[from %s] %zu records after the failures, %zu "
              "before", files ? "the file" : "memory", again, first);
}

static void check_align(void) {
    bt2_align_config_t config;
    bt2_align_config_init(&config);
    config.index_path = INDEX;
    config.nthreads = 3;
    config.log_fn = log_fn;
    int err = BT2_OK;
    bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);
    if (ctx == NULL) {
        CHECK_MSG(0, "bt2_align_create: %s", bt2_strerror(err));
        return;
    }
    bt2_test_hold_worker_exit(HOLD_MS);
    size_t first = align(ctx, 0, BT2_TEST_THREAD_WORKER, 0, NULL);
    align(ctx, 0, BT2_TEST_THREAD_WRITER, 1, "could not start the output writer thread");
    align(ctx, 0, BT2_TEST_THREAD_READER, 1, "could not start the read-ahead thread");
    align(ctx, 0, BT2_TEST_THREAD_WORKER, 1, "could not start alignment thread 1 of 3");
    align(ctx, 0, BT2_TEST_THREAD_WORKER, 3, "could not start alignment thread 3 of 3");
    align_again(ctx, 0, first);
    first = align(ctx, 1, BT2_TEST_THREAD_WORKER, 0, NULL);
    align(ctx, 1, BT2_TEST_THREAD_WORKER, 2, "could not start alignment thread 2 of 3");
    align_again(ctx, 1, first);
    bt2_test_hold_worker_exit(0);
    bt2_align_destroy(ctx);
}

/* Build REF at three threads with the pool's second start failing (fail)
   or none failing. */
static void build(bt2_build_ctx_t *ctx, int fail) {
    int before = count_threads();
    g_want = "could not start index-building pool thread 2 of 2";
    g_saw = 0;
    bt2_test_fail_thread_start(BT2_TEST_THREAD_POOL, fail ? 2 : 0);
    int rc = bt2_build_run(ctx, NULL);
    bt2_test_fail_thread_start(BT2_TEST_THREAD_POOL, 0);
    int after = count_threads_back_to(before);
    const char *what = fail ? "pool thread 2 of 2" : "no failure";
    if (fail) {
        const char *error = bt2_build_last_error(ctx);
        CHECK_MSG(rc == BT2_ERR_INTERNAL, "[%s] the build returned %s, not "
                  "BT2_ERR_INTERNAL", what, bt2_strerror(rc));
        CHECK_MSG(error != NULL && strstr(error, g_want) != NULL, "[%s] the "
                  "error does not name the start: \"%s\"", what,
                  error != NULL ? error : "(none)");
        CHECK_MSG(g_saw, "[%s] log_fn never got \"%s\"", what, g_want);
    } else {
        CHECK_MSG(rc == BT2_OK, "[%s] the build returned %s: %s", what,
                  bt2_strerror(rc), bt2_build_last_error(ctx));
        CHECK_MSG(file_exists(BUILT ".1.bt2"), "[%s] no %s", what, BUILT ".1.bt2");
    }
    CHECK_MSG(before < 0 || after == before, "[%s] %d threads before the "
              "build, %d after", what, before, after);
    printf("test_thread_start_failure[build, %s]: %s; threads %d, then %d\n",
           what, bt2_strerror(rc), before, after);
}

static void check_build(void) {
    bt2_build_config_t config;
    bt2_build_config_init(&config);
    const char *refs[] = { REF };
    config.ref_paths = refs;
    config.n_ref_paths = 1;
    config.output_base = BUILT;
    config.nthreads = 3;
    config.log_fn = log_fn;
    int err = BT2_OK;
    bt2_build_ctx_t *ctx = bt2_build_create(&config, &err);
    if (ctx == NULL) {
        CHECK_MSG(0, "bt2_build_create: %s", bt2_strerror(err));
        return;
    }
    build(ctx, 1);
    build(ctx, 0);
    bt2_build_destroy(ctx);
    cleanup_index(BUILT);
}

int main(void) {
    if (!TEST_HAS_THREADS) {
        printf("test_thread_start_failure: skipped (no threads)\n");
        return TEST_SKIP;
    }
    warm_up_threads();
    if (!read_reads()) {
        fprintf(stderr, "FAIL: could not read %d reads from %s\n", N_READS, READS);
        return 1;
    }
    check_align();
    free_reads();
    check_build();
    if (g_failures != 0) {
        fprintf(stderr, "test_thread_start_failure: %d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_thread_start_failure: PASSED\n");
    return 0;
}
