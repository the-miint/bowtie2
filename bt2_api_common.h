/*
 * Internal helpers shared by the aligner and builder libraries
 * (bt2_api_common.cpp). Not part of the public C API.
 */

#ifndef BT2_API_COMMON_H
#define BT2_API_COMMON_H

#include "bt2_api.h"

/*
 * Returns 1 if a config's nthreads can be used. Otherwise returns 0 and, if
 * log_fn is set, logs why at BT2_LOG_ERROR; bt2_align_create and
 * bt2_build_create then refuse the config with BT2_ERR_INVALID_CONFIG.
 * nthreads must be at least 1, and exactly 1 in a WebAssembly build without
 * pthreads, which cannot start a thread.
 */
int bt2_check_nthreads(int nthreads, bt2_log_fn log_fn, void *log_user_data);

/*
 * Write msg, then ": " and detail when detail is not NULL, into buf (size
 * bytes; cut short to fit, and NUL-terminated). Allocates nothing, for the
 * error paths that report an exception at the C API.
 */
void bt2_format_error(char *buf, size_t size, const char *msg, const char *detail);

/*
 * What the last bowtie() (bt2_search.cpp) and bowtie_build()
 * (bt2_build.cpp) threw, for bt2_align_run_files and bt2_build_run to
 * report: empty if the call did not fail on a throw. Each is written and
 * read under its library's lock.
 */
#define BT2_LAST_EXCEPTION_SIZE 1024
extern char bt2_align_last_exception[BT2_LAST_EXCEPTION_SIZE];
extern char bt2_build_last_exception[BT2_LAST_EXCEPTION_SIZE];

#endif /* BT2_API_COMMON_H */
