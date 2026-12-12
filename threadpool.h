#ifndef _THREAD_POOL_H_
#define _THREAD_POOL_H_

#include <atomic>
#include <condition_variable>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <map>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "start_thread.h"

template<typename T>
class threadsafe_queue {
private:
	mutable std::mutex mut;
	std::queue<T> data_queue;

public:
	threadsafe_queue() {}

	void push(T &&new_value) {
		std::lock_guard<std::mutex> lk(mut);
		data_queue.emplace(new_value);
	}

	bool try_pop(T& value) {
		std::lock_guard<std::mutex> lk(mut);
		if (data_queue.empty())
			return false;
		value = std::move(data_queue.front());
		data_queue.pop();
		return true;
	}

	size_t size() {
		std::lock_guard<std::mutex> lk(mut);
		return data_queue.size();
	}
};

class thread_pool
{
	std::atomic_bool done;
	int nthreads;
        std::map<std::thread::id, int> thread_id;
	threadsafe_queue<std::function<void()>> work_queue;
	std::vector<std::thread> threads;
        std::condition_variable cv;
        std::mutex m;

	void worker_thread() {
		while (!done) {
			std::function<void()> task;
                        if (work_queue.try_pop(task)) {
				task();
                        } else {
                                std::unique_lock<std::mutex> lock(m);
                                cv.wait(lock, [&] {return work_queue.size() != 0 || done; });
                        }
                }
	}
	// Tell the threads to end, wake each that waits, and join them all.
	void stop_and_join() {
		done = true;
		{
			std::lock_guard<std::mutex> lock(m);
			cv.notify_all();
		}
		for (std::thread &thread : threads) {
			thread.join();
		}
	}
public:
	thread_pool(int nthr):
		done(false), nthreads(nthr)
		{
			try {
				// Room for every thread first: a push that had to grow the
				// vector, and could not, would destroy the joinable
				// temporary it was handed, which ends the process.
				threads.reserve(nthreads > 0 ? nthreads : 0);
				for (int i = 0; i < nthreads; ++i) {
					threads.push_back(startThread(BT2_TEST_THREAD_POOL,
						"index-building pool thread", i + 1, nthreads,
						&thread_pool::worker_thread, this));
					thread_id[threads[i].get_id()] = i;
				}
			} catch (...) {
				// The threads that started end before the error goes on,
				// as the destructor, which does not run, would end them:
				// a joinable thread's destruction ends the process, and
				// destroying the condition variable while a thread waits
				// on it is undefined (glibc waits for the waiter, forever).
				stop_and_join();
				throw;
			}
		}
	~thread_pool() {
		stop_and_join();
	}

	template<typename Function, typename... Args>
	std::future<typename std::result_of<Function(Args...)>::type>
	submit(Function &&f, Args&&... args) {
		using result_type = typename std::result_of<Function(Args...)>::type;
		auto task = std::make_shared<std::packaged_task<result_type()>>(std::bind(std::forward<Function>(f), std::forward<Args>(args)...));
		std::future<result_type> res(task->get_future());
                work_queue.push([task] { (*task)(); });
                std::unique_lock<std::mutex> lock(m);
                cv.notify_one();
                return res;
	}

        int size() {
                return nthreads;
        }

        int thread_id_to_int(std::thread::id id) {
                return thread_id[id];
        }

        template<typename T, typename Function>
        void parallel_for(T start, T end, T stride, Function &&f) {
                T range = end - start;
                T block_size = range / (nthreads);
                T block_start = start;
                T block_end = block_start + block_size;
                if (block_size == 0)
                        block_end = end;
                std::vector<std::future<void>> res;
                while (block_start < end) {
                        res.emplace_back(submit(f, block_start, block_end, stride));
                        block_start = block_end;
                        block_end = block_end + block_size;
                        if (block_end >= end)
                                block_end = end;
                }
                for (size_t i = 0; i < res.size(); i++)
                        res[i].get();
        }
};

#endif
