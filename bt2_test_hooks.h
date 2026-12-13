/*
 * Fault injection for the API tests. Under BUILD_TESTING, CMakeLists.txt
 * compiles bt2_test_hooks.cpp into the libraries the tests in tests/api
 * link and defines BT2_TEST_HOOKS for them, PUBLIC, so that whatever links
 * one compiles with it too. Without it the library side below compiles to
 * empty inline functions.
 *
 * The tests (C) arm the hooks; the library (C++) calls them where it
 * starts a thread (start_thread.h), where an alignment worker's thread
 * ends, and where a thread of the index builder's pool takes a block.
 */
#ifndef BT2_TEST_HOOKS_H_
#define BT2_TEST_HOOKS_H_

#ifdef __cplusplus
extern "C" {
#endif

/* The threads bowtie2 starts: an alignment worker, the read-ahead reader,
   an output file's writer, and a thread of the index builder's pool. */
enum {
	BT2_TEST_THREAD_WORKER = 0,
	BT2_TEST_THREAD_READER = 1,
	BT2_TEST_THREAD_WRITER = 2,
	BT2_TEST_THREAD_POOL = 3,
	BT2_TEST_THREAD_KINDS = 4
};

/* Make the k-th start of a thread of `kind` from now on fail as a start the
   system refuses does (std::system_error, EAGAIN), and every start after it
   succeed; k = 0 makes none fail. */
void bt2_test_fail_thread_start(int kind, int k);

/* Hold each alignment worker's thread for `ms` milliseconds after the
   worker has counted itself done, before the thread ends; 0 for none. */
void bt2_test_hold_worker_exit(int ms);

/* Make the k-th block of the suffix array the index builder's pool takes
   from now on fail as one whose file cannot be written does (bowtie2
   throws 1), and every block after it succeed; k = 0 makes none fail.
   Only a build at more than one thread has a pool: at one, the builder
   takes each block itself and never reaches this hook. */
void bt2_test_fail_index_block(int k);

#ifdef __cplusplus
}

#ifdef BT2_TEST_HOOKS
/* Before a thread of `kind` starts: throws if this is the start to fail. */
void bt2_test_thread_starting(int kind);
/* As an alignment worker's thread ends. */
void bt2_test_worker_exiting();
/* As a thread of the index builder's pool takes a block: throws if this
   is the one to fail. */
void bt2_test_index_block_starting();
#else
inline void bt2_test_thread_starting(int) {}
inline void bt2_test_worker_exiting() {}
inline void bt2_test_index_block_starting() {}
#endif

#endif /* __cplusplus */

#endif /* BT2_TEST_HOOKS_H_ */
