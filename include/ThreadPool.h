//
// Created by wolverindev on 03.05.17.
//

#pragma once


#include "Thread.h"
#include "Mutex.h"
#include "Synchronized.h"
#include <functional>
#include <vector>
#include <deque>
#include <condition_variable>

namespace threads {
    typedef std::function<void()> ThreadPoolTask;
    class ThreadPool {
        public:
            ThreadPool(int numThreads) noexcept;
            ~ThreadPool() noexcept;

            //ThreadPool(int minThreads, int maxThreads) noexcept;

            bool execute(const ThreadPoolTask&);

            bool waitFor(timespec timeout);

            /**
             * @param timeout
             * @param delay The time needed to process
             * @return success
             */
            bool waitFor(const timespec* timeout = nullptr, timespec* delay = nullptr);
        private:
            void inizalisizeThreads();
            Thread spawnNewThread();
            void threadExecutor();

            void threadDied();

            int minThreads;
            int maxThreads;
            int runningThreads = 0;
            bool running;

            std::mutex taskLock;
            std::condition_variable taskCond;
            std::deque<ThreadPoolTask> tasks;
            Synchronized<int> currentlyHandling = 0;

            Mutex threadLock;
            std::vector<Thread> threads;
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