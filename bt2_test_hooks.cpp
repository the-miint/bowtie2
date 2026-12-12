/*
 * The test builds' fault injection (bt2_test_hooks.h). Compiled only into
 * the libraries the API tests link, with BT2_TEST_HOOKS defined.
 */
#include "bt2_test_hooks.h"

#include <atomic>
#include <chrono>
#include <system_error>
#include <thread>

namespace {

/* For each kind: the start that is to fail, counted down at each start;
   0 when none is. */
std::atomic<int> g_fail_in[BT2_TEST_THREAD_KINDS];
std::atomic<int> g_hold_ms(0);
std::atomic<int> g_fail_block_in(0);

/* Count `left` down at one event: whether this is the one (it was 1). */
bool counted_down(std::atomic<int>& left) {
	int now = left.load();
	while (now > 0 && !left.compare_exchange_weak(now, now - 1)) {
	}
	return now == 1;
}

}

extern "C" void bt2_test_fail_thread_start(int kind, int k) {
	g_fail_in[kind] = k > 0 ? k : 0;
}

extern "C" void bt2_test_hold_worker_exit(int ms) {
	g_hold_ms = ms > 0 ? ms : 0;
}

extern "C" void bt2_test_fail_index_block(int k) {
	g_fail_block_in = k > 0 ? k : 0;
}

void bt2_test_thread_starting(int kind) {
	if (counted_down(g_fail_in[kind])) {
		if (kind == BT2_TEST_THREAD_POOL) {
			// Let the pool threads that did start reach their wait on the
			// pool's condition variable first: a pool that then ends them
			// without waking them hangs on every run, not on some.
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
	}
}

void bt2_test_index_block_starting() {
	if (counted_down(g_fail_block_in)) {
		throw 1;
	}
}

void bt2_test_worker_exiting() {
	int ms = g_hold_ms.load();
	if (ms > 0) {
		std::this_thread::sleep_for(std::chrono::milliseconds(ms));
	}
}
