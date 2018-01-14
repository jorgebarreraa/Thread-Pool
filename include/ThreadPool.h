#pragma once

#include "Thread.h"
#include "Future.h"
#include "Mutex.h"
#include <condition_variable>
#include <functional>
#include <vector>
#include <deque>

#define sc std::chrono
namespace threads {
    typedef std::function<void()> ThreadPoolTask;
    template <typename _Ret>
    using TypedThreadPoolTask = std::function<_Ret()>;

    namespace impl {
        struct LaterTask {
            const ThreadPoolTask task;
            const sc::system_clock::time_point time_point;
        };
    }

    class ThreadPool {
        public:
            explicit ThreadPool(int numThreads);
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


            bool executeLater(const ThreadPoolTask&, const sc::system_clock::time_point&);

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
        private:
            void initializeThreads();
            Thread* spawnNewThread();
            void threadExecutor();
            void threadDied();
            void updateNextExecute();

            bool running;

            std::mutex executorLock;
            std::mutex taskFinishLock;
            std::condition_variable taskCond;
            std::condition_variable taskFinishCond;
            std::deque<ThreadPoolTask> tasks;
            std::deque<impl::LaterTask*> laterTasks;
            sc::system_clock::time_point nextExecute;

            std::mutex handleCountLock;
            size_t handingCount = 0;

            Mutex threadLock;
            std::vector<Thread*> threads;
            int minThreads;
            int maxThreads;
            int runningThreads = 0;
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