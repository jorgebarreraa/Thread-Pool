#include "../include/Future.h"
#include "../include/ThreadPool.h"

using namespace threads;
using namespace threads::impl;


threads::ThreadPool* impl::waitPool = new threads::ThreadPool(0, 20, "future pool");

void FutureHandleData::triggerWaiters(std::shared_ptr<impl::FutureHandleData> lock) {
	this->waitCondition.notify_all();

	auto async_copy = this->asyncWait;
	for(const auto& entry : async_copy) {
		if(entry.first == 0 || waitPool->cancelExecute(entry.first)) //Still waiting
			waitPool->execute([lock, entry]() { entry.second(lock->result.get()); });
	}

	this->asyncWait.clear();
}

void FutureHandleData::addTimedWaiter(const std::function<void(void*)>& fn, const std::chrono::system_clock::time_point& point) {
	auto id = waitPool->executeLater([fn]{
	    fn(nullptr);
    }, point);
	this->asyncWait.push_back({(uintptr_t) id, fn});
}

FutureHandleData::~FutureHandleData() {
	this->waitCondition.notify_all();

	for(const auto& entry : this->asyncWait) { //The future has no response/timed out
		if(entry.first == 0 || waitPool->cancelExecute(entry.first)) {
			waitPool->execute([entry]() { entry.second(nullptr); });
		}
	}
	this->asyncWait.clear();
}