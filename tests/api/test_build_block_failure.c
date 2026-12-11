/*
 * A block of the suffix array that fails at more than one thread (its file
 * cannot be written: bowtie2 throws) fails the build, and the build returns
 * with none of its threads running and nothing it freed still in use.
 *
 * At nthreads=3 the builder's calling thread and its pool of two take the
 * blocks between them. The test fails the 1st, the 9th and the 40th block
 * taken (through the test builds' hook, bt2_test_hooks.h); which thread
 * takes each is up to the race, and either way the build must return an
 * error (not hang: a pool thread's failed block is never marked done) and,
 * where threads are counted (Linux), leave as many as before it. Under the
 * ASan lanes, freeing what the pool's threads still use is caught. Then a
 * build on the same context, with nothing failing, succeeds.
 *
 * Run from PROJECT_SOURCE_DIR, where the example reference lives.
 */
#include "bt2_api.h"
#include "bt2_test_hooks.h"
#include "test_helpers.h"
#include <stdio.h>

#define REF   "example/reference/lambda_virus.fa"
#define BUILT TEST_SCRATCH_DIR "/build_block_failure"

static int g_failures = 0;

static void build(bt2_build_ctx_t *ctx, int k) {
    int before = count_threads();
    bt2_test_fail_index_block(k);
    int rc = bt2_build_run(ctx, NULL);
    bt2_test_fail_index_block(0);
    int after = count_threads();
    if (k > 0) {
        CHECK_MSG(rc != BT2_OK, "[block %d failing] the build succeeded", k);
    } else {
        CHECK_MSG(rc == BT2_OK, "[no failure] the build returned %s: %s",
                  bt2_strerror(rc), bt2_build_last_error(ctx));
        CHECK_MSG(file_exists(BUILT ".1.bt2"), "[no failure] no %s", BUILT ".1.bt2");
    }
    CHECK_MSG(before < 0 || after == before, "[block %d failing] %d threads "
              "before the build, %d after", k, before, after);
    printf("test_build_block_failure[block %d failing]: %s; threads %d, then %d\n",
           k, bt2_strerror(rc), before, after);
}

int main(void) {
    if (!TEST_HAS_THREADS) {
        printf("test_build_block_failure: skipped (no threads)\n");
        return TEST_SKIP;
    }
    warm_up_threads();
    bt2_build_config_t config;
    bt2_build_config_init(&config);
    const char *refs[] = { REF };
    config.ref_paths = refs;
    config.n_ref_paths = 1;
    config.output_base = BUILT;
    config.nthreads = 3;
    config.quiet = 1;
    int err = BT2_OK;
    bt2_build_ctx_t *ctx = bt2_build_create(&config, &err);
    if (ctx == NULL) {
        fprintf(stderr, "FAIL: bt2_build_create: %s\n", bt2_strerror(err));
        return 1;
    }
    build(ctx, 1);
    build(ctx, 9);
    build(ctx, 40);
    build(ctx, 0);
    bt2_build_destroy(ctx);
    cleanup_index(BUILT);
    if (g_failures != 0) {
        fprintf(stderr, "test_build_block_failure: %d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_build_block_failure: PASSED\n");
    return 0;
}
