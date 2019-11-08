#include "../include/Future.h"
#include "../include/ThreadPool.h"

using namespace threads;
using namespace threads::impl;

std::unique_ptr<ThreadPool> impl::wait_pool{std::make_unique<threads::ThreadPool>(0, 20, "future pool")};

void FutureHandleData::triggerWaiters(std::shared_ptr<impl::FutureHandleData> lock) {
	this->waitCondition.notify_all();

	for(const auto& entry : this->asyncWait) {
		if(entry.first == 0 || wait_pool->cancelExecute(entry.first)) //Still waiting
			wait_pool->execute([lock, entry]() { entry.second(lock->result.get()); });
	}

	this->asyncWait.clear();
}

void FutureHandleData::addTimedWaiter(const std::function<void(void*)>& fn, const std::chrono::system_clock::time_point& point) {
	auto id = wait_pool->executeLater([fn]{
	    fn(nullptr);
    }, point);
	this->asyncWait.push_back({(uintptr_t) id, fn});
}

FutureHandleData::~FutureHandleData() {
    return;
	this->waitCondition.notify_all();

	for(const auto& entry : this->asyncWait) { //The future has no response/timed out
		if(entry.first == 0 || wait_pool->cancelExecute(entry.first)) {
			wait_pool->execute([entry]() { entry.second(nullptr); });
		}
	}
	this->asyncWait.clear();
}