#pragma once

#include "Thread.h"
#include "Future.h"
#include <mutex>
#include <condition_variable>
#include <functional>
#include <vector>
#include <deque>
#include <map>

#define sc std::chrono
namespace threads {
    typedef std::function<void()> ThreadPoolTask;
    template <typename _Ret>
    using TypedThreadPoolTask = std::function<_Ret()>;

    namespace impl {
        struct LaterTask {
            LaterTask(const ThreadPoolTask &task, const sc::system_clock::time_point &time_point) : task(task), time_point(time_point) {}

            const ThreadPoolTask task;
            const sc::system_clock::time_point time_point;
        };
    }

    typedef uintptr_t tracking_id;
    class ThreadPool {
        public:
            explicit ThreadPool(size_t numThreads, const std::string& thread_prefix = "pool executor ");
		    explicit ThreadPool(size_t min_thread, size_t max_thread, const std::string& thread_prefix = "pool executor ");

            ThreadPool(ThreadPool&) = delete;
            ThreadPool(ThreadPool&&) = delete;
            ThreadPool(const ThreadPool&) = delete;
            ThreadPool(const ThreadPool&&) = delete;
            //explicit ThreadPool(int minThreads, int maxThreads); TODO here
            virtual ~ThreadPool();

            bool execute(const ThreadPoolTask&);

            template <typename T>
            Future<T> execute(const TypedThreadPoolTask<T>& fn){
                Future<T> result;
                if(!execute([result, fn](){
                    result.executionSucceed(fn());
                })) result.executionFailed();
                return result;
            }


            tracking_id executeLater(const ThreadPoolTask&, const sc::system_clock::time_point&);
            bool cancelExecute(tracking_id);

            template <typename T>
            Future<T> executeLater(const TypedThreadPoolTask<T>& fn, const sc::system_clock::time_point& time_point) {
                Future<T> result;
                if(!executeLater([result, fn](){
                    result.executionSucceed(fn());
                }, time_point)) result.executionFailed();
                return result;
            }

            void shutdown();

            template <typename _Per,typename _CLock>
            bool wait_for(sc::duration<_Per, _CLock> duration){ return wait_for(sc::system_clock::now() + duration); };
            bool wait_for(sc::system_clock::time_point until = sc::system_clock::time_point());

            size_t executingThreads();
            size_t waitingTasks();
            size_t executingTasks();

            size_t threadCount();
            size_t setThreads(size_t);
			void setThreads(size_t, size_t);
            size_t increaseThreads(size_t num = 1);
            size_t decreaseThreads(size_t num = 1);
        private:
            void initializeThreads();
            std::unique_ptr<Thread> spawnNewThread();
            void threadExecutor();
            void threadDied();
            void updateNextExecute();
		    void updateThreadCount();

            std::string thread_prefix{};
            bool running = false;
            bool eraseThreads = false;

            std::mutex executorLock{};
            std::mutex taskFinishLock{};
            std::condition_variable taskCond{};
            std::condition_variable taskFinishCond{};
            std::deque<ThreadPoolTask> tasks{};
            std::deque<std::unique_ptr<impl::LaterTask>> laterTasks{};
            sc::system_clock::time_point nextExecute{};

            std::mutex handleCountLock{};
            size_t handingCount = 0;

            std::recursive_mutex threadLock{};
            std::vector<std::unique_ptr<Thread>> threads{};
            size_t thread_count = 0;

            size_t min_thread_count = 1;
            size_t max_thread_count = 1;
    };

    class Scheduler;
    struct SchedulerTask {
        SchedulerTask() = default;
        Scheduler* scheduler = nullptr;
            std::recursive_mutex lock{};

        std::string name{};
        std::function<void()> executor;
        std::function<void()> warpedExecutor;
        std::chrono::microseconds frequency{};
        size_t circles = 0;
        size_t circlesLeft = 0;

        tracking_id current_task = 0;
        std::chrono::system_clock::time_point scheduled_execute;
    };
    typedef std::shared_ptr<SchedulerTask> SchedulingTask;

    class Scheduler {
        public:
            explicit Scheduler(size_t, const std::string& thread_prefix = "scheduler");
            Scheduler(Scheduler&) = delete;
            Scheduler(const Scheduler&) = delete;
            Scheduler(Scheduler&&) = delete;
            Scheduler(const Scheduler&&) = delete;
            ~Scheduler();

            ThreadPool* executor() { return this->_executor; }

            SchedulingTask schedule(const std::string& name, const std::function<void()>& task, const std::chrono::microseconds& frequency, size_t circles = 0 /* unlimited */);

            SchedulingTask task(const std::string& name);

            bool cancelTask(const std::string& name);
			void shutdown();
        private:
            inline void executeTask(const std::shared_ptr<SchedulerTask>&);

            std::string name{};

            ThreadPool* _executor = nullptr;
            std::recursive_mutex tasks_lock{};
            std::deque<std::shared_ptr<SchedulerTask>> tasks_pending{};
    };
#undef sc
}