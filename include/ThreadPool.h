#pragma once

#include "Thread.h"
#include "Future.h"
#include "Mutex.h"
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
            ThreadPool(ThreadPool&) = delete;
            ThreadPool(ThreadPool&&) = delete;
            ThreadPool(const ThreadPool&) = delete;
            ThreadPool(const ThreadPool&&) = delete;
            //explicit ThreadPool(int minThreads, int maxThreads); TODO here
            ~ThreadPool();

            bool execute(const ThreadPoolTask&);

            template <typename T>
            Future<T> execute(const TypedThreadPoolTask<T>& fn){
                Future<T> result;
                if(!execute([result, fn](){
                    result.executionSucceed(fn());
                    result.waitForLaterExecute();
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
                    result.waitForLaterExecute();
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
            size_t increaseThreads(size_t num = 1);
            size_t decreaseThreads(size_t num = 1);
        private:
            void initializeThreads();
            Thread* spawnNewThread();
            void threadExecutor();
            void threadDied();
            void updateNextExecute();

            std::string thread_prefix{};
            bool running = false;
            bool eraseThreads = false;

            std::mutex executorLock{};
            std::mutex taskFinishLock{};
            std::condition_variable taskCond{};
            std::condition_variable taskFinishCond{};
            std::deque<ThreadPoolTask> tasks{};
            std::deque<impl::LaterTask*> laterTasks{};
            sc::system_clock::time_point nextExecute{};

            std::mutex handleCountLock{};
            size_t handingCount = 0;

            Mutex threadLock{};
            std::vector<Thread*> threads{};
            size_t thread_count = 0;
    };

    class Scheduler;
    struct SchedulerTask {
        SchedulerTask() = default;
        Scheduler* scheduler = nullptr;
        threads::Mutex lock{};

        std::string name{};
        std::function<void()> executor;
        std::function<void()> warpedExecutor;
        std::chrono::microseconds frequency;
        size_t circles = 0;
        size_t circlesLeft = 0;

        tracking_id current_task = 0;
        std::chrono::high_resolution_clock::time_point last_execute;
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
        private:
            inline void executeTask(const std::shared_ptr<SchedulerTask>&);

            std::string name{};

            ThreadPool* _executor = nullptr;
            threads::Mutex tasks_lock{};
            std::deque<std::shared_ptr<SchedulerTask>> tasks_pending{};
    };
    /*
    namespace impl {
        struct RepeatingTask {
            std::string name = "";
            std::function<void()> task;
            int amount = -1;
            int runsLeft = -1;
            bool canceled = false;
            timespec lastExecution = {0, 0};
            bool executing = false;

            timespec minRate = {};
            std::function<void()> taskExecutor;
        };
    }

    class RepeatingTaskPool {
        public:
            explicit RepeatingTaskPool(int numThreads) noexcept;
            ~RepeatingTaskPool() noexcept;

            bool execute(std::string taskName,const std::function<void()>& task, sc::duration<sc::system_clock> delay = sc::duration<sc::system_clock>());

            bool execute(std::string name, std::function<void()> task, int amount, timespec minRate);
            bool execute(std::string name, std::function<void()> task, int amount = -1, const timespec* minRate = nullptr);
            bool cancelTask(std::string name);

            std::vector<impl::RepeatingTask*> getTasks();
            std::vector<impl::RepeatingTask*> getInfinityTasks();

            size_t getTaskCount();
            size_t getInfinityTaskCount();
        private:
            static void* invokerTask(void* ptrPool);

            bool running;
            pthread_t* invokerTaskHandle = nullptr;
            ThreadPool* pool;
            std::deque<impl::RepeatingTask*> tasks;
            std::mutex taskLock;
    };
     */

#undef sc
}