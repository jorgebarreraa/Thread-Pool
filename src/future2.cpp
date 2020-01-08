#include "../include/future2.h"
#include "../include/ThreadPool.h"

using namespace threads;

extern std::unique_ptr<ThreadPool> impl::wait_pool;

void threads::impl::schedule_callback(const std::function<void()> &callback) {
    impl::wait_pool->execute(callback);
}