//
// Created by wolverindev on 03.05.17.
//

#pragma once


#include "Thread.h"
#include "Mutex.h"
#include "future/CFuture.h"
#include <condition_variable>
#include <functional>
#include <vector>
#include <deque>

namespace threads {
    typedef std::function<void()> ThreadPoolTask;
    template <typename _Ret>
    using TypedThreadPoolTask = std::function<_Ret()>;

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

            void shutdown();

            template <typename _Per,typename _CLock>
            bool wait_for(std::chrono::duration<_Per, _CLock> duration){ return wait_for(std::chrono::system_clock::now() + duration); };
            bool wait_for(std::chrono::time_point<std::chrono::system_clock> until = std::chrono::time_point<std::chrono::system_clock>());

            size_t executingThreads();
            size_t waitingTasks();
            size_t executingTasks();
        private:
            void initializeThreads();
            Thread* spawnNewThread();
            void threadExecutor();
            void threadDied();

            bool running;

            std::mutex executorLock;
            std::mutex taskFinishLock;
            std::condition_variable taskCond;
            std::condition_variable taskFinishCond;
            std::deque<ThreadPoolTask> tasks;

            std::mutex handleCountLock;
            size_t handingCount = 0;

            Mutex threadLock;
            std::vector<Thread*> threads;
            int minThreads;
            int maxThreads;
            int runningThreads = 0;
    };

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

    class RepeatingTaskPool {
        public:
            RepeatingTaskPool(int numThreads) noexcept;
            ~RepeatingTaskPool() noexcept;

            bool execute(std::string name, std::function<void()> task, int amount, timespec minRate);
            bool execute(std::string name, std::function<void()> task, int amount = -1, const timespec* minRate = nullptr);
            bool cancelTask(std::string name);

            std::vector<RepeatingTask*> getTasks();
            std::vector<RepeatingTask*> getInfinityTasks();

            int getTaskCount();
            int getInfinityTaskCount();
        private:
            static void* invokerTask(void* ptrPool);

            bool running;
            pthread_t* invokerTaskHandle = nullptr;
            ThreadPool* pool;
            std::vector<RepeatingTask*> tasks;
            pthread_mutex_t taskLock = PTHREAD_MUTEX_INITIALIZER;
    };
}