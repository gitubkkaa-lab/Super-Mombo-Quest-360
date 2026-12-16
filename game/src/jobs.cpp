#include "jobs.h"

#include <atomic>
#include <thread>
#include <vector>

#include "platform.h"

namespace mq {

void parallel_for(int n, const std::function<void(int)> &fn)
{
	if (n <= 0)
		return;
	int workers = std::min(platform::worker_count(), n - 1);
	std::atomic<int> next { 0 };
	auto work = [&] {
		for (int i; (i = next.fetch_add(1)) < n;)
			fn(i);
	};
	std::vector<std::thread> threads;
	threads.reserve((size_t)workers);
	for (int w = 0; w < workers; w++)
		threads.emplace_back([&, w] {
			platform::worker_started(w);
			work();
		});
	work();
	for (std::thread &t : threads)
		t.join();
}

} // namespace mq
