/*
 * A run returns only once its alignment worker threads have ended: they
 * are joined, not left to end on their own. A host whose threads come from
 * a fixed pool (WebAssembly's Workers) gets each one back before the next
 * run starts threads.
 *
 * Each worker is held as it ends (bt2_test_hooks.h), after it has counted
 * itself done; the run aligns at three threads, and where threads are
 * counted (Linux) no more may be alive when it returns than before it.
 * Elsewhere the test skips.
 *
 * Run from PROJECT_SOURCE_DIR, where the example index and reads live.
 */
#include "bt2_api.h"
#include "bt2_test_hooks.h"
#include "test_helpers.h"
#include <stdio.h>

#define INDEX "example/index/lambda_virus"
#define READS "example/reads/reads_1.fq"
#define HOLD_MS 300

int main(void) {
    if (!TEST_HAS_THREADS || count_threads() < 0) {
        printf("test_align_joins_workers: skipped (threads not counted here)\n");
        return TEST_SKIP;
    }
    bt2_align_config_t config;
    bt2_align_config_init(&config);
    config.index_path = INDEX;
    config.nthreads = 3;
    config.quiet = 1;
    int err = BT2_OK;
    bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);
    if (ctx == NULL) {
        fprintf(stderr, "FAIL: bt2_align_create: %s\n", bt2_strerror(err));
        return 1;
    }
    warm_up_threads();
    bt2_test_hold_worker_exit(HOLD_MS);
    int before = count_threads_settled();
    bt2_align_output_t *out = NULL;
    const char *inputs[] = { READS };
    int rc = bt2_align_run_files(ctx, inputs, 1, NULL, 0, &out, NULL);
    int after = count_threads_back_to(before);
    bt2_test_hold_worker_exit(0);

    int failed = 0;
    if (rc != BT2_OK) {
        fprintf(stderr, "FAIL: run returned %s: %s\n", bt2_strerror(rc),
                bt2_align_last_error(ctx));
        failed = 1;
    }
    if (after > before) {
        fprintf(stderr, "FAIL: %d threads before the run, %d when it returned\n",
                before, after);
        failed = 1;
    }
    printf("test_align_joins_workers: threads %d, then %d\n", before, after);
    bt2_align_output_free(out);
    bt2_align_destroy(ctx);
    if (failed) return 1;
    printf("test_align_joins_workers: PASSED\n");
    return 0;
}
