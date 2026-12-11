/*
 * A thread bowtie2 cannot start (pthread_create refuses it, as WebAssembly's
 * does once a fixed pool of Workers is used up) fails the run with an error
 * naming that thread, leaves no thread of the run behind, and leaves the
 * context usable. For each thread a run starts:
 *
 *   - Alignment at nthreads=3 starts the output writer, the read-ahead
 *     reader and three workers, in that order. The test fails the writer's
 *     start, the reader's, the first worker's, and the third worker's, with
 *     the first two running (each is held as it ends, so it still is when
 *     the third fails). The run (bt2_align_run, on reads held in memory)
 *     must return BT2_ERR_INTERNAL with no output and an error naming the
 *     thread.
 *   - The index builder at nthreads=3 starts a pool of two threads. The
 *     test fails the second, with the first running. The run must return
 *     BT2_ERR_INTERNAL with an error naming the thread, and bowtie2's
 *     message must reach log_fn.
 *
 * Where threads are counted (Linux), each failed run must leave as many as
 * there were before it (counted once a first thread has come and gone: a
 * sanitizer's own thread starts with the first). Then the same context runs again, with no start
 * failing, and succeeds.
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

/* Whether log_fn got a line holding g_want (the build's message). */
static const char *g_want;
static int g_saw;

static void log_fn(void *user_data, int level, const char *msg) {
    (void)user_data;
    (void)level;
    if (g_want != NULL && strstr(msg, g_want) != NULL) g_saw = 1;
}

/* Align READS at three threads with the `kind` start numbered `k` failing
   (k = 0: none), and check what came of it: `want` is the start the error
   names, or NULL for a run that must succeed. */
static void align(bt2_align_ctx_t *ctx, int kind, int k, const char *want) {
    int before = count_threads();
    bt2_test_fail_thread_start(kind, k);
    bt2_align_output_t *out = NULL;
    bt2_input_t input;
    bt2_input_init(&input);
    input.names = (const char **)g_names;
    input.seqs = (const char **)g_seqs;
    input.quals = (const char **)g_quals;
    input.n_reads = g_n_reads;
    int rc = bt2_align_run(ctx, &input, &out, NULL);
    bt2_test_fail_thread_start(kind, 0);
    int after = count_threads();

    if (want == NULL) {
        CHECK_MSG(rc == BT2_OK, "[no failure] run returned %s: %s",
                  bt2_strerror(rc), bt2_align_last_error(ctx));
        CHECK_MSG(out != NULL && out->n_records > 0, "[no failure] no records");
    } else {
        const char *error = bt2_align_last_error(ctx);
        CHECK_MSG(rc == BT2_ERR_INTERNAL, "[%s] run returned %s, not "
                  "BT2_ERR_INTERNAL", want, bt2_strerror(rc));
        CHECK_MSG(out == NULL, "[%s] the run failed but set an output", want);
        CHECK_MSG(error != NULL && strstr(error, want) != NULL, "[%s] the "
                  "error does not name the start: \"%s\"", want,
                  error != NULL ? error : "(none)");
    }
    CHECK_MSG(before < 0 || after == before, "[%s] %d threads before the "
              "run, %d after", want != NULL ? want : "no failure", before, after);
    printf("test_thread_start_failure[align, %s]: %s; threads %d, then %d\n",
           want != NULL ? want : "no failure", bt2_strerror(rc), before, after);
    bt2_align_output_free(out);
}

static void check_align(void) {
    bt2_align_config_t config;
    bt2_align_config_init(&config);
    config.index_path = INDEX;
    config.nthreads = 3;
    config.quiet = 1;
    int err = BT2_OK;
    bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);
    if (ctx == NULL) {
        CHECK_MSG(0, "bt2_align_create: %s", bt2_strerror(err));
        return;
    }
    bt2_test_hold_worker_exit(HOLD_MS);
    align(ctx, BT2_TEST_THREAD_WRITER, 1, "could not start the output writer thread");
    align(ctx, BT2_TEST_THREAD_READER, 1, "could not start the read-ahead thread");
    align(ctx, BT2_TEST_THREAD_WORKER, 1, "could not start alignment thread 1 of 3");
    align(ctx, BT2_TEST_THREAD_WORKER, 3, "could not start alignment thread 3 of 3");
    align(ctx, BT2_TEST_THREAD_WORKER, 0, NULL);
    bt2_test_hold_worker_exit(0);
    bt2_align_destroy(ctx);
}

/* Build REF at three threads with the pool's second start failing (fail)
   or none failing. */
static void build(bt2_build_ctx_t *ctx, int fail) {
    int before = count_threads();
    g_want = "could not start index-building thread 2 of 2";
    g_saw = 0;
    bt2_test_fail_thread_start(BT2_TEST_THREAD_POOL, fail ? 2 : 0);
    int rc = bt2_build_run(ctx, NULL);
    bt2_test_fail_thread_start(BT2_TEST_THREAD_POOL, 0);
    int after = count_threads();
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
