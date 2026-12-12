/*
 * Helper program: reads a FASTQ file into memory arrays, aligns via
 * bt2_align_run() (in-memory API), and dumps results as TSV to stdout.
 * Output format matches api_dump for comparison.
 *
 * Usage: api_dump_memory <index> <reads.fq> [reads2.fq] [options...]
 * (the options are api_dump's)
 */
#include "bt2_api.h"
#include "test_helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <index> <reads.fq> [reads2.fq] [options...]\n", argv[0]);
        return 1;
    }

    bt2_align_config_t config;
    bt2_align_config_init(&config);
    config.index_path = argv[1];
    config.quiet = 1;

    /* Determine reads files and where options start */
    const char *reads1_path = argv[2];
    const char *reads2_path = NULL;
    int opt_start = 3;
    if (argc > 3 && strncmp(argv[3], "--", 2) != 0) {
        reads2_path = argv[3];
        opt_start = 4;
    }

    /* Parse option flags (same as api_dump.c) */
    for (int i = opt_start; i < argc; i++) {
        if (strcmp(argv[i], "--k") == 0 && i + 1 < argc)
            config.k = atoi(argv[++i]);
        else if (strcmp(argv[i], "--report-all") == 0)
            config.report_all = 1;
        else if (strcmp(argv[i], "--trim5") == 0 && i + 1 < argc)
            config.trim5 = atoi(argv[++i]);
        else if (strcmp(argv[i], "--trim3") == 0 && i + 1 < argc)
            config.trim3 = atoi(argv[++i]);
        else if (strcmp(argv[i], "--ma") == 0 && i + 1 < argc)
            config.match_bonus = atoi(argv[++i]);
        else if (strcmp(argv[i], "--mp") == 0 && i + 1 < argc)
            config.mismatch_penalty = atoi(argv[++i]);
        else if (strcmp(argv[i], "--np") == 0 && i + 1 < argc)
            config.n_penalty = atoi(argv[++i]);
        else if (strcmp(argv[i], "--rdg-open") == 0 && i + 1 < argc)
            config.read_gap_open = atoi(argv[++i]);
        else if (strcmp(argv[i], "--rdg-extend") == 0 && i + 1 < argc)
            config.read_gap_extend = atoi(argv[++i]);
        else if (strcmp(argv[i], "--rfg-open") == 0 && i + 1 < argc)
            config.ref_gap_open = atoi(argv[++i]);
        else if (strcmp(argv[i], "--rfg-extend") == 0 && i + 1 < argc)
            config.ref_gap_extend = atoi(argv[++i]);
        else if (strcmp(argv[i], "--score-min") == 0 && i + 1 < argc)
            config.score_min = argv[++i];
        else if (strcmp(argv[i], "--min-insert") == 0 && i + 1 < argc)
            config.min_insert = atoi(argv[++i]);
        else if (strcmp(argv[i], "--max-insert") == 0 && i + 1 < argc)
            config.max_insert = atoi(argv[++i]);
        else if (strcmp(argv[i], "--mate-orient") == 0 && i + 1 < argc) {
            i++;
            if (strcmp(argv[i], "RF") == 0) config.mate_orientation = BT2_MATE_RF;
            else if (strcmp(argv[i], "FF") == 0) config.mate_orientation = BT2_MATE_FF;
            else config.mate_orientation = BT2_MATE_FR;
        }
        else if (strcmp(argv[i], "--no-mixed") == 0)
            config.no_mixed = 1;
        else if (strcmp(argv[i], "--no-discordant") == 0)
            config.no_discordant = 1;
        else if (strcmp(argv[i], "--dovetail") == 0)
            config.dovetail = 1;
        else if (strcmp(argv[i], "--no-contain") == 0)
            config.no_contain = 1;
        else if (strcmp(argv[i], "--no-overlap") == 0)
            config.no_overlap = 1;
        else if (strcmp(argv[i], "--nofw") == 0)
            config.nofw = 1;
        else if (strcmp(argv[i], "--norc") == 0)
            config.norc = 1;
        else if (strcmp(argv[i], "--seed-mm") == 0 && i + 1 < argc)
            config.seed_mismatches = atoi(argv[++i]);
        else if (strcmp(argv[i], "--seed-len") == 0 && i + 1 < argc)
            config.seed_length = atoi(argv[++i]);
        else if (strcmp(argv[i], "--max-dp-fail") == 0 && i + 1 < argc)
            config.max_dp_failures = atoi(argv[++i]);
        else if (strcmp(argv[i], "--max-seed-rounds") == 0 && i + 1 < argc)
            config.max_seed_rounds = atoi(argv[++i]);
        else if (strcmp(argv[i], "--lowseeds") == 0 && i + 1 < argc)
            config.lowseeds = argv[++i];
        else if (strcmp(argv[i], "--no-exact-upfront") == 0)
            config.no_exact_upfront = 1;
        else if (strcmp(argv[i], "--no-1mm-upfront") == 0)
            config.no_1mm_upfront = 1;
        else if (strcmp(argv[i], "--deterministic-seeds") == 0)
            config.deterministic_seeds = 1;
        else if (strcmp(argv[i], "--mm") == 0)
            config.memory_mapped = 1;
        else if (strcmp(argv[i], "--no-unal") == 0)
            config.no_unal = 1;
        else if (strcmp(argv[i], "--xeq") == 0)
            config.xeq = 1;
        else if (strcmp(argv[i], "--rg-id") == 0 && i + 1 < argc)
            config.rg_id = argv[++i];
        else if (strcmp(argv[i], "--ignore-quals") == 0)
            config.ignore_quals = 1;
        else if (strcmp(argv[i], "--reorder") == 0)
            config.reorder = 1;
        else if (strcmp(argv[i], "--local") == 0)
            config.local_align = 1;
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            config.seed = atoll(argv[++i]);
        else if (strcmp(argv[i], "--threads") == 0 && i + 1 < argc)
            config.nthreads = atoi(argv[++i]);
        else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    int err;
    bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);
    if (!ctx) {
        fprintf(stderr, "bt2_align_create failed: %s\n", bt2_strerror(err));
        return 1;
    }

    /* Read mate 1 */
    char **names1 = NULL, **seqs1 = NULL, **quals1 = NULL;
    size_t n1 = 0;
    char *backing1 = NULL;
    if (read_fastq(reads1_path, &names1, &seqs1, &quals1, &n1, &backing1) != 0) {
        fprintf(stderr, "Failed to read %s\n", reads1_path);
        bt2_align_destroy(ctx);
        return 1;
    }

    /* Read mate 2 if provided */
    char **names2 = NULL, **seqs2 = NULL, **quals2 = NULL;
    size_t n2 = 0;
    char *backing2 = NULL;
    int paired = (reads2_path != NULL);
    if (paired) {
        if (read_fastq(reads2_path, &names2, &seqs2, &quals2, &n2, &backing2) != 0) {
            fprintf(stderr, "Failed to read %s\n", argv[3]);
            free(names1); free(seqs1); free(quals1); free(backing1);
            bt2_align_destroy(ctx);
            return 1;
        }
    }

    bt2_input_t input;
    bt2_input_init(&input);
    input.names = (const char **)names1;
    input.seqs  = (const char **)seqs1;
    input.quals = (const char **)quals1;
    input.n_reads = n1;
    if (paired) {
        input.names2 = (const char **)names2;
        input.seqs2  = (const char **)seqs2;
        input.quals2 = (const char **)quals2;
        input.n_reads2 = n2;
    }

    bt2_align_output_t *output = NULL;
    int rc = bt2_align_run(ctx, &input, &output, NULL);
    if (rc != BT2_OK) {
        fprintf(stderr, "bt2_align_run failed: %s (%s)\n",
                bt2_strerror(rc), bt2_align_last_error(ctx));
        free(names1); free(seqs1); free(quals1); free(backing1);
        free(names2); free(seqs2); free(quals2); free(backing2);
        bt2_align_destroy(ctx);
        return 1;
    }

    for (size_t i = 0; i < output->n_records; i++) {
        printf("%s\t%d\t%s\t%lld\t%d\t%s\t%s\t%lld\t%lld\t%s\t%s",
               output->qname[i],
               output->flag[i],
               output->rname[i],
               (long long)output->pos[i],
               (int)output->mapq[i],
               output->cigar[i],
               output->rnext[i],
               (long long)output->pnext[i],
               (long long)output->tlen[i],
               output->seq[i],
               output->qual[i]);
        printf("\t%d", output->tag_as[i]);
        printf("\t%d", output->tag_nm[i]);
        printf("\t%s", output->tag_md[i] ? output->tag_md[i] : "");
        printf("\t%s", output->tag_yt[i] ? output->tag_yt[i] : "");
        printf("\n");
    }

    bt2_align_output_free(output);
    free(names1); free(seqs1); free(quals1); free(backing1);
    free(names2); free(seqs2); free(quals2); free(backing2);
    bt2_align_destroy(ctx);
    return 0;
}
