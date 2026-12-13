/*
 * Starting one of bowtie2's threads, so that a start the system refuses
 * says which thread it was.
 */
#ifndef START_THREAD_H_
#define START_THREAD_H_

#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "bt2_test_hooks.h"

/* Start a thread running f(args...): one of bowtie2's threads of `kind`
   (bt2_test_hooks.h). A start the system refuses throws std::system_error,
   its code kept, saying "could not start <what>", followed by " <k> of <n>"
   when n > 0. */
template<typename Function, typename... Args>
std::thread startThread(int kind, const char *what, int k, int n,
                        Function&& f, Args&&... args)
{
	try {
		bt2_test_thread_starting(kind);
		return std::thread(std::forward<Function>(f), std::forward<Args>(args)...);
	} catch(const std::system_error& e) {
		std::string message = std::string("could not start ") + what;
		if(n > 0) {
			message += " " + std::to_string(k) + " of " + std::to_string(n);
		}
		throw std::system_error(e.code(), message);
	}
}

#endif /* START_THREAD_H_ */
