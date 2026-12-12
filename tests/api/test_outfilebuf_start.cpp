/*
 * OutFileBuf starts its writer thread only once its file is open, and a
 * constructor that throws leaves neither a thread nor a file descriptor
 * behind (a C++ unit test):
 *   - a file it cannot open throws (bowtie2's int 1), with no writer thread
 *     running, which would end the process as the half-built object's
 *     joinable thread is destroyed;
 *   - a writer thread that cannot start (bt2_test_hooks.h) throws a
 *     std::system_error naming it, with the file it opened closed, or, for
 *     standard output, left open.
 * Each for the constructors that take a file name (a std::string and a
 * const char *). Threads are counted on Linux and descriptors where
 * opening a file counts (test_helpers.h). Without threads (WebAssembly
 * without pthreads) no writer can start, and the constructors that would
 * start one are checked only for the failures.
 */
#include "filebuf.h"
#include "bt2_test_hooks.h"
#include "test_helpers.h"
#include <cstdio>
#include <string>
#include <system_error>
#include <fcntl.h>

static int g_failures = 0;

static const std::string MISSING = "/nonexistent-bt2-test-dir/out.sam";
static const std::string WRITABLE = std::string(TEST_SCRATCH_DIR) + "/outfilebuf_start.sam";

// Construct an OutFileBuf on `path` (through the std::string constructor,
// or the const char * one) and report what it threw: "int <n>", the
// system_error's what(), or "" for nothing.
static std::string construct(const std::string& path, bool by_string) {
    try {
        if (by_string) {
            OutFileBuf out(path, false, true);
        } else {
            OutFileBuf out(path.c_str(), false, true);
        }
    } catch (int e) {
        return "int " + std::to_string(e);
    } catch (const std::system_error& e) {
        return e.what();
    }
    return "";
}

static void check(const char *what, const std::string& path, bool by_string,
                  bool fail_writer, const std::string& want) {
    int threads = count_threads_settled();
    int fds = count_open_fds();
    if (fail_writer) bt2_test_fail_thread_start(BT2_TEST_THREAD_WRITER, 1);
    std::string got = construct(path, by_string);
    bt2_test_fail_thread_start(BT2_TEST_THREAD_WRITER, 0);
    const char *ctor = by_string ? "std::string" : "const char *";
    // want: what the message starts with, or "" for nothing thrown
    bool as_wanted = want.empty() ? got.empty()
                                  : got.compare(0, want.size(), want) == 0;
    CHECK_MSG(as_wanted, "[%s, %s] threw \"%s\", not \"%s\"", what, ctor,
              got.c_str(), want.c_str());
    int threads_after = count_threads_back_to(threads);
    CHECK_MSG(threads < 0 || threads_after <= threads, "[%s, %s] %d threads "
              "before, %d after", what, ctor, threads, threads_after);
    CHECK_MSG(fds < 0 || count_open_fds() == fds, "[%s, %s] %d descriptors "
              "open before, %d after", what, ctor, fds, count_open_fds());
}

int main() {
    warm_up_threads();
    for (int by_string = 0; by_string <= 1; by_string++) {
        check("a file it cannot open", MISSING, by_string, false, "int 1");
        check("a writer thread that cannot start", WRITABLE, by_string, true,
              "could not start the output writer thread");
        // Without threads (WebAssembly without pthreads) no writer starts.
        if (TEST_HAS_THREADS) {
            check("nothing failing", WRITABLE, by_string, false, "");
        }
    }

    // Standard output: a writer that cannot start throws, and stdout stays
    // open.
    bt2_test_fail_thread_start(BT2_TEST_THREAD_WRITER, 1);
    std::string got;
    try {
        OutFileBuf out(true);
    } catch (const std::system_error& e) {
        got = e.what();
    }
    bt2_test_fail_thread_start(BT2_TEST_THREAD_WRITER, 0);
    CHECK_MSG(got.find("could not start the output writer thread") == 0,
              "[standard output] threw \"%s\"", got.c_str());
    CHECK_MSG(fcntl(fileno(stdout), F_GETFD) != -1, "[standard output] stdout "
              "was closed");

    std::remove(WRITABLE.c_str());
    if (g_failures != 0) {
        std::fprintf(stderr, "test_outfilebuf_start: %d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("test_outfilebuf_start: PASSED\n");
    return 0;
}
