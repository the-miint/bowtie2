/*
 * An empty reference file among the build's inputs is skipped with a
 * warning naming it, the index is built from the others, and what the build read the
 * empty file with is freed (the ASan lanes' leak check sees it otherwise).
 *
 * Run from PROJECT_SOURCE_DIR, where the example reference lives.
 */
#include "bt2_api.h"
#include "test_helpers.h"
#include <stdio.h>
#include <string.h>

#define EMPTY TEST_SCRATCH_DIR "/empty_reference.fa"
#define BUILT TEST_SCRATCH_DIR "/empty_reference"

static int g_failures = 0;
static int g_warned = 0;

static void log_fn(void *user_data, int level, const char *msg) {
    (void)user_data;
    (void)level;
    /* The warning names the empty file */
    if (strstr(msg, "Empty fasta file: '" EMPTY "'") != NULL) g_warned = 1;
}

int main(void) {
    FILE *f = fopen(EMPTY, "w");
    if (f == NULL) {
        fprintf(stderr, "FAIL: could not create %s\n", EMPTY);
        return 1;
    }
    fclose(f);

    bt2_build_config_t config;
    bt2_build_config_init(&config);
    const char *refs[] = { EMPTY, "example/reference/lambda_virus.fa" };
    config.ref_paths = refs;
    config.n_ref_paths = 2;
    config.output_base = BUILT;
    config.log_fn = log_fn;
    int err = BT2_OK;
    bt2_build_ctx_t *ctx = bt2_build_create(&config, &err);
    if (ctx == NULL) {
        fprintf(stderr, "FAIL: bt2_build_create: %s\n", bt2_strerror(err));
        return 1;
    }
    int rc = bt2_build_run(ctx, NULL);
    CHECK_MSG(rc == BT2_OK, "the build returned %s: %s", bt2_strerror(rc),
              bt2_build_last_error(ctx));
    CHECK_MSG(g_warned, "log_fn never got the warning naming %s", EMPTY);
    CHECK_MSG(file_exists(BUILT ".1.bt2"), "no %s", BUILT ".1.bt2");
    bt2_build_destroy(ctx);
    cleanup_index(BUILT);
    remove(EMPTY);
    if (g_failures != 0) {
        fprintf(stderr, "test_build_empty_reference: %d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_build_empty_reference: PASSED\n");
    return 0;
}
