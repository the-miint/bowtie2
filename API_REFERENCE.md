# Bowtie2 C API Reference

Reentrant C API for embedding bowtie2 alignment and index building in
long-running processes. Designed for the
[GPL-boundary](https://github.com/the-miint/GPL-boundary) integration
pattern.

**Header:** `bt2_api.h`
**License:** GPL-3.0-or-later (same as bowtie2)
**Version:** 0.5.1

## Table of Contents

- [Quick Start](#quick-start)
- [Building](#building)
  - [WebAssembly](#webassembly)
- [Aligner API](#aligner-api)
  - [Configuration](#aligner-configuration)
  - [Context Lifecycle](#aligner-context-lifecycle)
  - [File-Based Alignment](#file-based-alignment)
  - [In-Memory Alignment](#in-memory-alignment)
  - [Output Format](#output-format)
  - [Statistics](#alignment-statistics)
- [Index Builder API](#index-builder-api)
  - [Configuration](#builder-configuration)
  - [Context Lifecycle](#builder-context-lifecycle)
  - [Running a Build](#running-a-build)
- [Error Handling](#error-handling)
- [Log Callback](#log-callback)
- [Thread Safety](#thread-safety)
  - [Threads](#threads)
- [Memory Management](#memory-management)
- [Complete Examples](#complete-examples)
- [Linking](#linking)

---

## Quick Start

```c
#include "bt2_api.h"

/* Build an index */
bt2_build_config_t bconfig;
bt2_build_config_init(&bconfig);
const char *refs[] = {"genome.fa"};
bconfig.ref_paths = refs;
bconfig.n_ref_paths = 1;
bconfig.output_base = "my_index";

int err;
bt2_build_ctx_t *bctx = bt2_build_create(&bconfig, &err);
bt2_build_run(bctx, NULL);
bt2_build_destroy(bctx);

/* Align reads against it */
bt2_align_config_t aconfig;
bt2_align_config_init(&aconfig);
aconfig.index_path = "my_index";

bt2_align_ctx_t *actx = bt2_align_create(&aconfig, &err);

bt2_input_t input;
bt2_input_init(&input);
const char *names[] = {"read1", "read2"};
const char *seqs[]  = {"ACGTACGTACGT", "TGCATGCATGCA"};
input.names = names;
input.seqs = seqs;
input.n_reads = 2;

bt2_align_output_t *output;
bt2_align_stats_t stats;
bt2_align_run(actx, &input, &output, &stats);

for (size_t i = 0; i < output->n_records; i++) {
    printf("%s\t%d\t%s\t%lld\n",
           output->qname[i], output->flag[i],
           output->rname[i], (long long)output->pos[i]);
}

bt2_align_output_free(output);
bt2_align_destroy(actx);
```

---

## Building

### Prerequisites

- C++11 compiler (GCC 4.8+, Clang 3.3+)
- CMake 3.5+
- zlib development headers
- pthreads (a WebAssembly build can do without them: see
  [WebAssembly](#webassembly))

### Library Targets

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

This produces:

| Target | Description |
|--------|-------------|
| `libbowtie2-align-s-lib.a` | Aligner library (32-bit index) |
| `libbowtie2-align-l-lib.a` | Aligner library (64-bit index) |
| `libbowtie2-build-s-lib.a` | Builder library (32-bit index) |
| `libbowtie2-build-l-lib.a` | Builder library (64-bit index) |
| `libbowtie2-combined-s-lib.a` | Both aligner + builder (32-bit) |

Use the `-s` (small) variants for references under 4 billion bases.
Use the `-l` (large) variants for larger references.
Use the combined library when you need both aligner and builder in one binary.

### Sanitizer Builds

```bash
cmake .. -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_ASAN=ON
cmake .. -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_TSAN=ON
```

ASan and TSan are mutually exclusive.

### Running Tests

```bash
cd build && ctest --output-on-failure
```

The API tests (`tests/api`) are compiled with `NDEBUG` undefined, so their
`assert()`s check in every build type; the libraries keep their flags.

With `BUILD_TESTING` on (CTest's default) the libraries also compile
`bt2_test_hooks.cpp`, and are compiled with `BT2_TEST_HOOKS`, a PUBLIC
definition: whatever links one, the tests included, compiles with it too.
It is fault injection the tests arm (`bt2_test_hooks.h`): it makes a chosen
thread start fail, holds an alignment worker as it ends, or fails a block
of the index builder's suffix array; unarmed it changes nothing. A library
built for use elsewhere (`-DBUILD_TESTING=OFF`, or a build that compiles
the sources itself) has none of it.

### WebAssembly

The libraries build for wasm32 with Emscripten. Without pthreads the build
cannot start a thread, so it runs at `nthreads = 1` only: alignment then runs
on the calling thread (see [Threads](#threads)), and `bt2_align_create` and
`bt2_build_create` refuse any other `nthreads` with `BT2_ERR_INVALID_CONFIG`.

The `wasm` job of `.github/workflows/api-tests.yml` is the reference for this
build. It builds every target with emsdk 6.0.9 and runs every C API test under
node; ctest reports as skipped the ones that need what the module cannot see
of its own (`/dev/fd`, `/proc/self/maps`):

```bash
embuilder build zlib        # FindZLIB looks for the port when cmake runs
CF="-fwasm-exceptions -msse2 -msimd128 -sUSE_ZLIB=1"
LF="-fwasm-exceptions -sUSE_ZLIB=1 -sNODERAWFS=1 -sSTACK_SIZE=8MB -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1"
emcmake cmake -B build-wasm -DCMAKE_BUILD_TYPE=Release -DBOWTIE_MM=OFF \
    -DCMAKE_C_FLAGS="$CF" -DCMAKE_CXX_FLAGS="$CF" -DCMAKE_EXE_LINKER_FLAGS="$LF"
cmake --build build-wasm -j
cd build-wasm && ctest -R '^api-test_'   # each .js under node, from the source root
```

- `-fwasm-exceptions` is required: bowtie2 reports errors by throwing, and
  the API catches them.
- `-msse2 -msimd128` lets the SSE code compile to WebAssembly SIMD.
- `-sNODERAWFS=1` gives the tests node's file system, so they find
  `example/` as they do natively. A host that loads indexes another way does
  not need it.
- `BOWTIE_MM=OFF`: the lane builds without memory-mapped index loading, so
  `memory_mapped = 1` fails there (the option parser refuses `--mm`).
- The Python tests (`api-test-*`) compare the API with the native CLI, so
  they run in the native lanes only.

---

## Aligner API

### Aligner Configuration

See `bt2_api.h` for the full struct definition. Key fields listed below.

**`bt2_align_config_init(bt2_align_config_t *config)`**

Initialize config with safe defaults. Always call this before setting fields.
Safe to call with NULL (no-op).

#### Presets

| Constant | Value | Equivalent CLI Flag |
|----------|-------|-------------------|
| `BT2_PRESET_VERY_FAST` | 0 | `--very-fast` / `--very-fast-local` |
| `BT2_PRESET_FAST` | 1 | `--fast` / `--fast-local` |
| `BT2_PRESET_SENSITIVE` | 2 | `--sensitive` / `--sensitive-local` |
| `BT2_PRESET_VERY_SENSITIVE` | 3 | `--very-sensitive` / `--very-sensitive-local` |

When `local_align` is nonzero, the `-local` variant of each preset is used.

#### Mate Orientation

| Constant | Value | Equivalent CLI Flag |
|----------|-------|-------------------|
| `BT2_MATE_FR` | 0 | `--fr` (default) |
| `BT2_MATE_RF` | 1 | `--rf` |
| `BT2_MATE_FF` | 2 | `--ff` |

#### Sentinel Convention

Fields with default `-1` mean "use bowtie2's internal default" (which may vary
by alignment mode or preset). Fields with default `0` mean "off/disabled".
String fields with default `NULL` mean "not set".

#### Field Details

**Core fields:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `index_path` | NULL (required) | `-x` | Basename of a bowtie2 index |
| `seed` | 0 | `--seed` | Must be 0-2147483647 |
| `nthreads` | 1 | `-p` | Alignment worker threads. At 1, alignment runs on the calling thread (see [Threads](#threads)). Below 1, or above 1 in a WebAssembly build without pthreads, `bt2_align_create` returns `BT2_ERR_INVALID_CONFIG` |
| `preset` | `BT2_PRESET_SENSITIVE` | see Presets | Sensitivity/speed tradeoff |
| `local_align` | 0 | `--local` | 0 = end-to-end, nonzero = local |
| `quiet` | 1 | `--quiet` | Suppresses output when `log_fn` is NULL |
| `log_fn` | NULL | -- | Log callback. See [Log Callback](#log-callback) |
| `log_user_data` | NULL | -- | Opaque pointer passed to `log_fn` |

**Reporting:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `k` | 0 (not set) | `-k` | Report up to k alignments per read. 0 = use default (1) |
| `report_all` | 0 | `-a` | Report all alignments. MAPQ not meaningful |

**Trimming:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `trim5` | 0 | `--trim5` | Trim N bases from 5' end of each read |
| `trim3` | 0 | `--trim3` | Trim N bases from 3' end of each read |

**Scoring (sentinel -1 = mode-dependent default):**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `match_bonus` | -1 | `--ma` | Match bonus (0 for end-to-end, 2 for local) |
| `mismatch_penalty` | -1 | `--mp` | Max mismatch penalty (default: 6) |
| `n_penalty` | -1 | `--np` | Penalty for ambiguous chars (default: 1) |
| `read_gap_open` | -1 | `--rdg` arg1 | Read gap open penalty (default: 5) |
| `read_gap_extend` | -1 | `--rdg` arg2 | Read gap extend penalty (default: 3) |
| `ref_gap_open` | -1 | `--rfg` arg1 | Ref gap open penalty (default: 5) |
| `ref_gap_extend` | -1 | `--rfg` arg2 | Ref gap extend penalty (default: 3) |
| `score_min` | NULL | `--score-min` | Min score function string, e.g. `"L,-0.6,-0.6"` |

**Paired-end:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `min_insert` | -1 | `-I` | Min fragment length (default: 0) |
| `max_insert` | -1 | `-X` | Max fragment length (default: 500) |
| `mate_orientation` | `BT2_MATE_FR` | `--fr/--rf/--ff` | See Mate Orientation |
| `no_mixed` | 0 | `--no-mixed` | Suppress unpaired alignments for paired reads |
| `no_discordant` | 0 | `--no-discordant` | Suppress discordant pair alignments |
| `dovetail` | 0 | `--dovetail` | Allow dovetail mate overlap |
| `no_contain` | 0 | `--no-contain` | Disallow one mate containing the other |
| `no_overlap` | 0 | `--no-overlap` | Disallow any mate overlap |

**Strand:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `nofw` | 0 | `--nofw` | Don't align to forward strand |
| `norc` | 0 | `--norc` | Don't align to reverse-complement strand |

**Effort (sentinel -1 = preset-dependent default):**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `seed_mismatches` | -1 | `-N` | Max seed mismatches, 0 or 1 |
| `seed_length` | -1 | `-L` | Seed substring length, 1-32 |
| `max_dp_failures` | -1 | `-D` | Max consecutive extend failures before giving up |
| `max_seed_rounds` | -1 | `-R` | Max rounds of seed searches |

**SAM output:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `no_unal` | 0 | `--no-unal` | Suppress unaligned reads in output |
| `xeq` | 0 | `--xeq` | Use =/X instead of M in CIGAR strings |
| `rg_id` | NULL | `--rg-id` | Read group ID. **Note:** passed to the aligner but `RG:Z` tags are not yet included in `bt2_align_output_t` structured output. |

**Other:**

| Field | Default | CLI | Notes |
|-------|---------|-----|-------|
| `ignore_quals` | 0 | `--ignore-quals` | Treat all qualities as Phred 30 |
| `reorder` | 0 | `--reorder` | Preserve input order in output |

### Aligner Context Lifecycle

```c
/* Create */
bt2_align_ctx_t *bt2_align_create(
    const bt2_align_config_t *config,
    int *error_out);

/* Use (repeatable) */
int bt2_align_run(...);
int bt2_align_run_files(...);

/* Destroy */
void bt2_align_destroy(bt2_align_ctx_t *ctx);
```

**`bt2_align_create`** validates the config and checks that the index files
exist. Returns NULL on failure with the error code in `*error_out`.

**`bt2_align_destroy`** frees all resources. Safe to call with NULL.

A context can be reused for multiple `_run` / `_run_files` calls. It remains
valid after errors — you may retry with different input or destroy it.

### File-Based Alignment

```c
int bt2_align_run_files(
    bt2_align_ctx_t *ctx,
    const char **mate1_files, size_t n_mate1,
    const char **mate2_files, size_t n_mate2,
    bt2_align_output_t **output_out,
    bt2_align_stats_t *stats_out);
```

Aligns reads from FASTQ/FASTA files on disk.

- `mate1_files`: array of file paths for unpaired reads or mate 1.
- `mate2_files`: array of mate 2 file paths, or NULL for unpaired.
- `n_mate1` and `n_mate2` must be equal for paired-end.
- `output_out`: receives the output (caller must free with `bt2_align_output_free`).
- `stats_out`: receives statistics, or NULL to skip.

Returns `BT2_OK` on success.

### In-Memory Alignment

```c
int bt2_align_run(
    bt2_align_ctx_t *ctx,
    const bt2_input_t *input,
    bt2_align_output_t **output_out,
    bt2_align_stats_t *stats_out);
```

Aligns reads from in-memory string arrays. No file I/O.

#### Input Struct

```c
typedef struct {
    size_t        struct_size;  /* Set by bt2_input_init(). */
    const char  **names;        /* Read names [n_reads]. NULL defaults to "read". */
    const char  **seqs;         /* DNA sequences [n_reads]. Required. */
    const char  **quals;        /* Phred+33 quality strings [n_reads]. NULL for default (I). */
    size_t        n_reads;      /* Number of reads. 0 for empty input. */
    const char  **names2;       /* Mate 2 names. NULL for unpaired. */
    const char  **seqs2;        /* Mate 2 sequences. NULL for unpaired. */
    const char  **quals2;       /* Mate 2 qualities. NULL for default. */
    size_t        n_reads2;     /* Must equal n_reads for paired-end. */
} bt2_input_t;
```

Always call `bt2_input_init(&input)` before setting fields.

**Unpaired alignment:** Set `names`, `seqs`, `quals` (optional), and `n_reads`.
Leave all mate 2 fields NULL/zero.

**Paired-end alignment:** Set both mate 1 and mate 2 fields. `n_reads` must
equal `n_reads2`.

**Quality encoding:** Phred+33 ASCII (standard Illumina). When `quals` is NULL,
all bases receive quality 'I' (Phred 40).

**Empty input:** `n_reads = 0` returns `BT2_OK` with an empty output
(`output->n_records == 0`).

### Output Format

```c
typedef struct {
    size_t        struct_size;
    size_t        n_records;    /* Number of alignment records. */

    /* Mandatory SAM fields — arrays of length n_records */
    const char  **qname;        /* Read names. */
    int32_t      *flag;         /* SAM flags (bitfield). */
    const char  **rname;        /* Reference name. "*" if unmapped. */
    int64_t      *pos;          /* 1-based position. 0 if unmapped. */
    uint8_t      *mapq;         /* Mapping quality (0-255). */
    const char  **cigar;        /* CIGAR string. "*" if unmapped. */
    const char  **rnext;        /* Mate reference. "*" if unavailable. */
    int64_t      *pnext;        /* Mate position. 0 if unavailable. */
    int64_t      *tlen;         /* Template length. 0 if unavailable. */
    const char  **seq;          /* Read sequence. */
    const char  **qual;         /* Quality string. */

    /* Optional SAM tags — arrays of length n_records */
    int32_t      *tag_as;       /* AS:i alignment score. */
    int32_t      *tag_xs;       /* XS:i second-best score. INT32_MIN if absent. */
    int32_t      *tag_nm;       /* NM:i edit distance. */
    const char  **tag_md;       /* MD:Z mismatch string. */
    const char  **tag_yt;       /* YT:Z pairing classification. */

    /* Optional SAM tags (v0.3) */
    int32_t      *tag_ys;       /* YS:i mate alignment score.
                                   INT32_MIN if not paired or no mate alignment. */
    int32_t      *tag_xn;       /* XN:i ambiguous bases in covered ref. 0 if unaligned. */
    int32_t      *tag_xm;       /* XM:i mismatches. 0 if unaligned. */
    int32_t      *tag_xo;       /* XO:i gap opens. 0 if unaligned. */
    int32_t      *tag_xg;       /* XG:i gap extensions (incl. opens). 0 if unaligned. */

    void         *_backing;     /* Internal. Do not access. */
} bt2_align_output_t;
```

The values in `tag_xm`, `tag_xo`, and `tag_xg` are computed with the same
`count_mm_go_gx()` walk used by the SAM text sink (see `aligner_result.h`),
so the columnar output is byte-for-byte equal to the SAM `XM:i`/`XO:i`/`XG:i`
tags. The `tag_ys` sentinel `INT32_MIN` distinguishes "unpaired / no mate
alignment" from a true score of zero; `tag_xn`/`tag_xm`/`tag_xo`/`tag_xg`
all default to `0` for unaligned records, matching the `tag_nm` convention.

The output uses a **Structure of Arrays (SOA)** layout for Arrow/columnar
compatibility. All arrays have length `n_records`. String pointers reference
a single contiguous backing allocation — do not free individual strings.

**Free with `bt2_align_output_free(output)`**. Safe to call with NULL.

#### SAM Flag Bits

Common flag values (same as SAM specification):

| Bit | Hex | Meaning |
|-----|-----|---------|
| 0x1 | 1 | Paired |
| 0x2 | 2 | Proper pair |
| 0x4 | 4 | Unmapped |
| 0x8 | 8 | Mate unmapped |
| 0x10 | 16 | Reverse strand |
| 0x20 | 32 | Mate reverse strand |
| 0x40 | 64 | First in pair |
| 0x80 | 128 | Second in pair |
| 0x100 | 256 | Secondary alignment |

### Alignment Statistics

```c
typedef struct {
    int64_t  n_reads;               /* Total records (reads or mates). */
    int64_t  n_aligned;             /* Records with at least one alignment. */
    int64_t  n_unaligned;           /* Records with no alignment. */
    int64_t  n_aligned_concordant;  /* Concordant pairs (paired-end). */
    int64_t  elapsed_ms;            /* Wall-clock milliseconds. */
} bt2_align_stats_t;
```

Pass NULL for `stats_out` if you don't need statistics.

---

## Index Builder API

### Builder Configuration

```c
typedef struct {
    size_t       struct_size;    /* Set by bt2_build_config_init(). */
    const char **ref_paths;      /* Array of FASTA file paths (required). */
    size_t       n_ref_paths;    /* Number of reference files (required, > 0). */
    const char  *output_base;    /* Output index basename (required). */
    int          nthreads;       /* Threads. Default: 1. */
    int64_t      seed;           /* Random seed. Default: 0. */
    int          offrate;        /* SA sampling rate: 1 in 2^N. Default: 4. */
    int          packed;         /* Packed strings (less RAM, slower). Default: 0. */
    int          quiet;          /* Suppress verbose output. Default: 1. */
    bt2_log_fn   log_fn;         /* Log callback. NULL to discard. */
    void        *log_user_data;  /* Passed to log_fn. */
} bt2_build_config_t;
```

Always call `bt2_build_config_init(&config)` before setting fields.

#### Field Details

| Field | Required | Default | Notes |
|-------|----------|---------|-------|
| `ref_paths` | Yes | NULL | Array of FASTA file paths. Supports `.gz` and `.zst` compression. |
| `n_ref_paths` | Yes | 0 | Must be >= 1. |
| `output_base` | Yes | NULL | Index files written as `<base>.1.bt2`, `<base>.2.bt2`, etc. |
| `nthreads` | No | 1 | Threads for index construction. At 1 the build starts no thread. Below 1, or above 1 in a WebAssembly build without pthreads, `bt2_build_create` returns `BT2_ERR_INVALID_CONFIG`. |
| `seed` | No | 0 | Must be 0-2147483647. |
| `offrate` | No | 4 | Suffix array sampling rate. Lower = larger index, faster alignment. |
| `packed` | No | 0 | Nonzero uses 2-bit packed encoding (half the RAM, slower build). |

### Builder Context Lifecycle

```c
/* Create — validates config and checks reference files exist */
bt2_build_ctx_t *bt2_build_create(
    const bt2_build_config_t *config,
    int *error_out);

/* Build — writes .bt2 files to disk */
int bt2_build_run(
    bt2_build_ctx_t *ctx,
    bt2_build_stats_t *stats_out);

/* Destroy */
void bt2_build_destroy(bt2_build_ctx_t *ctx);
```

### Running a Build

`bt2_build_run` writes 6 index files:

| File | Contents |
|------|----------|
| `<base>.1.bt2` | Forward BWT |
| `<base>.2.bt2` | Forward suffix array sampling |
| `<base>.3.bt2` | Reference metadata |
| `<base>.4.bt2` | Reference sequence (2-bit packed) |
| `<base>.rev.1.bt2` | Reverse BWT |
| `<base>.rev.2.bt2` | Reverse suffix array sampling |

On error, partially-written files are cleaned up automatically.

#### Builder Statistics

```c
typedef struct {
    int64_t  elapsed_ms;    /* Wall-clock milliseconds. */
} bt2_build_stats_t;
```

Pass NULL for `stats_out` if you don't need timing.

---

## Error Handling

### Error Codes

| Code | Value | Meaning |
|------|-------|---------|
| `BT2_OK` | 0 | Success |
| `BT2_ERR_NOMEM` | -1 | Out of memory |
| `BT2_ERR_INVALID_CONFIG` | -2 | Invalid or missing configuration |
| `BT2_ERR_INDEX` | -3 | Index file error (missing, corrupt, truncated) |
| `BT2_ERR_INPUT` | -4 | Input error (bad reads, missing files) |
| `BT2_ERR_INTERNAL` | -5 | Internal bowtie2 error |

### Error Reporting Functions

```c
/* Category name for an error code. Thread-safe. Never returns NULL. */
const char *bt2_strerror(int error_code);

/* Detailed message from last failed operation on this context.
   Returns "" if no error. Safe with NULL (returns ""). */
const char *bt2_align_last_error(const bt2_align_ctx_t *ctx);
const char *bt2_build_last_error(const bt2_build_ctx_t *ctx);
```

### Error Recovery

Contexts remain valid after errors. You can retry or destroy:

```c
int rc = bt2_align_run(ctx, &input, &output, NULL);
if (rc != BT2_OK) {
    fprintf(stderr, "Error: %s — %s\n",
            bt2_strerror(rc), bt2_align_last_error(ctx));
    /* Context is still valid — can retry with different input */
}
```

The library never calls `exit()` or `abort()`. All errors are returned as
error codes. A corrupt index returns `BT2_ERR_INDEX`, not a crash.

This holds at any `nthreads`. Input bowtie2's reader rejects (mate files
with different read counts, a quality string shorter than its sequence)
fails the run with `BT2_ERR_INTERNAL`, whichever thread found it; bowtie2's
message, which names the problem, goes to `log_fn` (at the level its prefix
gives: see [Log Levels](#log-levels)). The run's other reads are not
returned.

`bt2_align_create` and `bt2_build_create` have no context to hold a message
when they refuse a config. For an unusable `nthreads` they log the reason
through the config's `log_fn` at `BT2_LOG_ERROR`, if one is set.

---

## Log Callback

```c
typedef void (*bt2_log_fn)(void *user_data, int level, const char *msg);
```

Set `config.log_fn` to receive diagnostic output. The callback receives
one line at a time (no trailing newline).

### Log Levels

| Level | Value | Content |
|-------|-------|---------|
| `BT2_LOG_ERROR` | 0 | Error messages |
| `BT2_LOG_WARN` | 1 | Warning messages |
| `BT2_LOG_INFO` | 2 | Progress, alignment summary, timing |
| `BT2_LOG_DEBUG` | 3 | Debug output (not currently used) |

Level detection is best-effort based on message prefix (`"Error:"`,
`"Warning:"`, etc.). Unrecognized prefixes default to `BT2_LOG_INFO`.

### Behavior

- **`log_fn` set, any `quiet` value:** Callback receives all output. The
  `quiet` flag is overridden internally so that progress messages and the
  alignment summary are produced for the callback.
- **`log_fn` NULL, `quiet` = 1:** All `std::cout` and `std::cerr` output
  is suppressed.
- **`log_fn` NULL, `quiet` = 0:** Output goes to stderr/stdout as normal
  (same as the native bowtie2 binary).

`log_fn` is called one call at a time. A line goes out when its newline is
written, on the thread that wrote it; text left without one goes out at the
end of the call, on the thread that called the API. At `nthreads = 1` every
call is on that thread. At `nthreads > 1` a worker's warnings (e.g. a read
too short to align) arrive on that worker's thread, and two threads writing
at once can split a line across calls or mix two lines in one, which then
gets the level of the prefix it starts with.

### Example

```c
void my_log(void *user_data, int level, const char *msg) {
    FILE *log = (FILE *)user_data;
    const char *prefix = level == BT2_LOG_ERROR ? "ERR" :
                         level == BT2_LOG_WARN  ? "WRN" : "INF";
    fprintf(log, "[%s] %s\n", prefix, msg);
}

bt2_align_config_t config;
bt2_align_config_init(&config);
config.log_fn = my_log;
config.log_user_data = stderr;
```

---

## Thread Safety

All API calls are serialized behind internal mutexes. You may call API
functions from any thread without external synchronization. However:

- Calls execute **sequentially**, not in parallel.
- Do not call API functions from within a `log_fn` callback (deadlock).
- Do not access a context from multiple threads simultaneously.

### What is safe

- Calling `bt2_align_run` from thread A and `bt2_build_run` from thread B.
- Calling `bt2_align_run` multiple times sequentially from the same thread.
- Calling `bt2_strerror` from any thread at any time.
- Calling `bt2_align_output_free` from any thread (after `_run` returns).

### What is NOT safe

- Calling `bt2_align_run` on the same context from two threads simultaneously.
- Calling `bt2_align_destroy` while another thread is in `bt2_align_run`.
- Calling any API function from within a `log_fn` callback.

### Threads

What a run starts, by `nthreads`:

| Call | `nthreads = 1` | `nthreads = N > 1` |
|------|----------------|--------------------|
| `bt2_align_run`, `bt2_align_run_files` | No thread: the worker, the read-ahead reader and the output writer run on the calling thread | N workers, one read-ahead reader and one output writer, all joined before the call returns |
| `bt2_build_run` | No thread | N - 1 worker threads for index construction, joined before the call returns |

No thread a run starts outlives it, so a host that runs threads on a fixed
pool (WebAssembly's Workers) has each one back before its next run.

A thread that cannot start (`pthread_create` refuses it: a process or
container thread limit, or a WebAssembly pool of Workers used up) fails the
run. The threads that did start are stopped and joined before the call
returns, and the context stays usable. The call returns `BT2_ERR_INTERNAL`,
and its last error names the thread:

- `bt2_align_run`: `bowtie2 driver threw an exception: could not start
  alignment thread 3 of 4: Resource temporarily unavailable` (the others:
  `the read-ahead thread`, `the output writer thread`);
- `bt2_align_run_files`: `bowtie2 alignment failed: could not start ...`,
  and bowtie2's own message goes to `log_fn`;
- `bt2_build_run`: `bowtie2-build failed: could not start index-building
  pool thread 2 of 2: ...`, and bowtie2's own message goes to `log_fn`.

A build at more than one thread that fails while the pool's threads work
(a block of the suffix array whose file cannot be written, on any of the
pool's threads) returns an error once they have stopped.

At one thread the read parsing the reader thread would overlap with the
search runs in line with it, so a run can be a few percent slower (on the
example reads, five runs each: 2.6% and 3.4% single-end from files and from
memory, within noise paired-end); the results are the same. The native
`bowtie2` binary keeps its threads at any `-p`.

`bt2_align_run` and `bt2_align_run_files` block `SIGPIPE` on the calling
thread (`pthread_sigmask`) once the index has loaded, and leave it blocked
(not on Windows).

---

## Memory Management

| Object | Allocated by | Freed by |
|--------|-------------|----------|
| `bt2_align_ctx_t` | `bt2_align_create` | `bt2_align_destroy` |
| `bt2_build_ctx_t` | `bt2_build_create` | `bt2_build_destroy` |
| `bt2_align_output_t` | `bt2_align_run` / `bt2_align_run_files` | `bt2_align_output_free` |
| Config structs | Caller (stack or heap) | Caller |
| `bt2_input_t` | Caller (stack or heap) | Caller |
| String arrays in input | Caller | Caller |
| String pointers in output | Library (backing buffer) | `bt2_align_output_free` |

**Config strings are deep-copied** by `_create`. You may free or modify
your config struct and its strings immediately after `_create` returns.

**Input arrays are read-only** during `_run`. You may free or modify them
after `_run` returns.

**Output string pointers** reference a single contiguous backing allocation.
Do not free individual strings — only call `bt2_align_output_free` on the
output struct itself.

All `_destroy` and `_free` functions are safe to call with NULL.

---

## Complete Examples

### Build Index and Align Reads

```c
#include "bt2_api.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    int err;

    /* Build index */
    bt2_build_config_t bconfig;
    bt2_build_config_init(&bconfig);
    const char *refs[] = {"reference.fa"};
    bconfig.ref_paths = refs;
    bconfig.n_ref_paths = 1;
    bconfig.output_base = "/tmp/my_index";
    bconfig.quiet = 1;

    bt2_build_ctx_t *bctx = bt2_build_create(&bconfig, &err);
    if (!bctx) {
        fprintf(stderr, "Build create failed: %s\n", bt2_strerror(err));
        return 1;
    }

    bt2_build_stats_t bstats;
    if (bt2_build_run(bctx, &bstats) != BT2_OK) {
        fprintf(stderr, "Build failed: %s\n", bt2_build_last_error(bctx));
        bt2_build_destroy(bctx);
        return 1;
    }
    printf("Index built in %lld ms\n", (long long)bstats.elapsed_ms);
    bt2_build_destroy(bctx);

    /* Align reads */
    bt2_align_config_t aconfig;
    bt2_align_config_init(&aconfig);
    aconfig.index_path = "/tmp/my_index";
    aconfig.preset = BT2_PRESET_VERY_SENSITIVE;
    aconfig.quiet = 1;

    bt2_align_ctx_t *actx = bt2_align_create(&aconfig, &err);
    if (!actx) {
        fprintf(stderr, "Align create failed: %s\n", bt2_strerror(err));
        return 1;
    }

    /* In-memory reads */
    bt2_input_t input;
    bt2_input_init(&input);
    const char *names[] = {"read_1", "read_2", "read_3"};
    const char *seqs[]  = {
        "ACGTACGTACGTACGTACGTACGTACGTACGT",
        "TGCATGCATGCATGCATGCATGCATGCATGCA",
        "NNNNNNNNNNNNNNNN"
    };
    input.names = names;
    input.seqs = seqs;
    input.n_reads = 3;
    /* quals = NULL: all bases get default quality 'I' (Phred 40) */

    bt2_align_output_t *output;
    bt2_align_stats_t astats;
    int rc = bt2_align_run(actx, &input, &output, &astats);
    if (rc != BT2_OK) {
        fprintf(stderr, "Align failed: %s\n", bt2_align_last_error(actx));
        bt2_align_destroy(actx);
        return 1;
    }

    /* Process results */
    printf("Aligned %lld/%lld reads in %lld ms\n",
           (long long)astats.n_aligned,
           (long long)astats.n_reads,
           (long long)astats.elapsed_ms);

    for (size_t i = 0; i < output->n_records; i++) {
        int mapped = !(output->flag[i] & 0x4);
        printf("  %s: %s at %s:%lld (MAPQ=%d, AS=%d)\n",
               output->qname[i],
               mapped ? "mapped" : "unmapped",
               output->rname[i],
               (long long)output->pos[i],
               output->mapq[i],
               output->tag_as[i]);
    }

    bt2_align_output_free(output);
    bt2_align_destroy(actx);
    return 0;
}
```

### Paired-End Alignment from Files

```c
bt2_align_config_t config;
bt2_align_config_init(&config);
config.index_path = "hg38_index";
config.nthreads = 8;
config.preset = BT2_PRESET_SENSITIVE;

int err;
bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);

const char *m1[] = {"sample_R1.fastq.gz"};
const char *m2[] = {"sample_R2.fastq.gz"};
bt2_align_output_t *output;
bt2_align_stats_t stats;

int rc = bt2_align_run_files(ctx, m1, 1, m2, 1, &output, &stats);
if (rc == BT2_OK) {
    printf("%lld concordant pairs\n",
           (long long)stats.n_aligned_concordant);
}

bt2_align_output_free(output);
bt2_align_destroy(ctx);
```

### Batch Processing with Context Reuse

```c
bt2_align_ctx_t *ctx = bt2_align_create(&config, &err);

for (int batch = 0; batch < n_batches; batch++) {
    bt2_input_t input;
    bt2_input_init(&input);
    input.names = batch_names[batch];
    input.seqs  = batch_seqs[batch];
    input.quals = batch_quals[batch];
    input.n_reads = batch_sizes[batch];

    bt2_align_output_t *output;
    int rc = bt2_align_run(ctx, &input, &output, NULL);
    if (rc == BT2_OK) {
        process_batch(output);
        bt2_align_output_free(output);
    }
    /* Context remains valid for next batch, even after errors */
}

bt2_align_destroy(ctx);
```

---

## Linking

### CMake

```cmake
find_library(BT2_ALIGN_LIB bowtie2-align-s-lib PATHS /path/to/bowtie2/build)
find_library(BT2_BUILD_LIB bowtie2-build-s-lib PATHS /path/to/bowtie2/build)

target_link_libraries(my_app ${BT2_ALIGN_LIB})
# or for both:
find_library(BT2_COMBINED_LIB bowtie2-combined-s-lib PATHS /path/to/bowtie2/build)
target_link_libraries(my_app ${BT2_COMBINED_LIB})
```

### Manual

```bash
gcc my_app.c -I/path/to/bowtie2 \
    -L/path/to/bowtie2/build \
    -lbowtie2-align-s-lib \
    -lstdc++ -lz -lpthread -lm
```

The libraries are C++ static archives. C callers must link with `-lstdc++`.

### Rust (via GPL-boundary build.rs)

```rust
println!("cargo:rustc-link-search=/path/to/bowtie2/build");
println!("cargo:rustc-link-lib=static=bowtie2-align-s-lib");
println!("cargo:rustc-link-lib=stdc++");
println!("cargo:rustc-link-lib=z");
```

---

## Changelog

### 0.5.1

- A thread that cannot start fails the run with `BT2_ERR_INTERNAL` and an
  error naming it, and the threads that did start are stopped and joined
  first (see [Threads](#threads)). An alignment worker that could not start
  used to leave the ones started before it running on memory the failed
  call had freed (a crash); the index builder's pool hung.
- `bt2_align_run` and `bt2_align_run_files` join their worker threads before
  returning. Before, the workers were detached and could still be ending
  when the call returned.
- `bt2_align_run`'s error after an exception in bowtie2 now carries the
  exception's message (`bowtie2 driver threw an exception: ...`), and so do
  `bt2_align_run_files`'s (`bowtie2 alignment failed: ...`) and
  `bt2_build_run`'s (`bowtie2-build failed: ...`), which said only that
  bowtie2 returned a non-zero exit code.
- At more than one thread, a block of the suffix array that fails on a
  pool thread (its file cannot be written) fails the build; the build used
  to wait for it forever. A build that fails while the pool's threads work
  stops them taking blocks, and waits for the blocks they are working on
  before freeing what those use.
- An output file that cannot be opened is an error again: the output
  writer's thread now starts after the file opens, so the failed
  constructor no longer ends the process (the bowtie2 aligner,
  `bowtie2-align-s` or `-l`, with an unwritable `-S` path aborted).
- The index builder at `nthreads > 1` frees the flags its threads mark
  finished blocks with, and they are atomic: they were a `volatile bool`
  array, never freed, and read and written by different threads without
  synchronization (a data race).
- A build that fails frees the reference inputs it opened, and an empty
  reference file's reader is freed; each leaked a buffer. The warning for
  an empty reference file names it (it named the whole input list).
- ABI: no struct changes. `BT2_API_VERSION_PATCH` bumped 0 → 1.

### 0.5.0

- At `nthreads = 1`, `bt2_align_run` and `bt2_align_run_files` start no
  thread: the worker, the read-ahead reader and the output writer run on the
  calling thread, and so does `log_fn`. This is what lets the API run in a
  WebAssembly build without pthreads (see [WebAssembly](#webassembly)).
- `bt2_align_create` refuses `nthreads` below 1 with
  `BT2_ERR_INVALID_CONFIG`. Before, `bt2_align_run` ran them at one thread
  and `bt2_align_run_files` failed when the option parser refused `-p`.
  `bt2_build_create` refuses them too; the build used to crash (SIGFPE). In
  a WebAssembly build without pthreads both refuse `nthreads` above 1. The
  reason goes to the config's `log_fn`.
- A run on input bowtie2 rejects (mate files with different read counts, a
  quality string shorter than its sequence) returns `BT2_ERR_INTERNAL` at any
  `nthreads`, and the context stays usable. It used to end the process.
- `log_fn` receives each line whole; a message written in several pieces
  used to arrive as several calls, only the first at its level.
- Each run closes the reference index files it opens; one descriptor leaked
  per run.
- ABI: no struct changes. `BT2_API_VERSION_MINOR` bumped 4 → 5, for the
  `nthreads` values `bt2_align_create` now refuses.

### 0.4.0

- Append six fields to `bt2_align_config_t`: `mismatch_penalty_min` (the MIN
  of `--mp MAX,MIN`), `lowseeds` (`-l/--lowseeds`), `no_exact_upfront`,
  `no_1mm_upfront`, `deterministic_seeds` (`-d/--deterministic-seeds`) and
  `memory_mapped` (`--mm`).
- An invalid `--mp` returns `BT2_ERR_INVALID_CONFIG` instead of aborting.
- With `memory_mapped`, each run unmaps the index files it mapped; mappings
  used to accumulate across runs on one context.
- ABI: fields appended only. `BT2_API_VERSION_MINOR` bumped 3 → 4.

### 0.3.0

- Append five optional SAM tag columns to `bt2_align_output_t`: `tag_ys`
  (YS:i mate score), `tag_xn` (XN:i ambiguous ref bases), `tag_xm` (XM:i
  mismatches), `tag_xo` (XO:i gap opens), `tag_xg` (XG:i gap extensions
  incl. opens). All five are populated from the same edit-list walk the SAM
  text sink uses, so columnar output is byte-equal to the SAM `XM`/`XO`/`XG`
  tags. Sentinel: `INT32_MIN` for `tag_ys` when not in a paired alignment;
  `0` for the others when the record is unaligned.
- ABI: fields appended only — no reordering, no type changes. Existing
  callers that read through `tag_yt` keep working unchanged.
  `BT2_API_VERSION_MINOR` bumped 2 → 3.

### 0.2.0

- Expanded `bt2_align_config_t` with 31 typed alignment-option fields
  (reporting, trimming, scoring, paired-end, strand, effort, output
  toggles). Appended after the v0.1 fields for ABI compatibility.

### 0.1.0

- Initial release: reentrant aligner + index-builder C API.
