//
// Created by wolverindev on 03.05.17.
//

#include <pthread.h>
#include <functional>
#include <vector>
#include <deque>

namespace threads {
    class ThreadPool {
        public:
            ThreadPool(int numThreads) noexcept;
            ~ThreadPool() noexcept;

            //ThreadPool(int minThreads, int maxThreads) noexcept;

            bool execute(std::function<void()>);

            bool waitFor(timespec timeout);

            /**
             * @param timeout
             * @param delay The time needed to process
             * @return success
             */
            bool waitFor(const timespec* timeout = nullptr, timespec* delay = nullptr);
        private:
            static void* threadExecutor(void* pool){
                ThreadPool* tpool = (ThreadPool*) pool;
                if(!tpool) return nullptr;

                tpool->threadExecutor();
                return nullptr;
            }

            void inizalisizeThreads();
            void threadExecutor();
            int minThreads;
            int maxThreads;
            int runningThreads;
            bool running;

            pthread_mutex_t taskLock = PTHREAD_MUTEX_INITIALIZER;
            std::deque<std::function<void()>> left;
            int currentlyHandling = 0;

            pthread_mutex_t threadLock = PTHREAD_MUTEX_INITIALIZER;
            std::vector<pthread_t> threads;
    };

    struct RepeatingTask {
        std::string name;
        std::function<void()> task;
        int amount = -1;
        int runsLeft = -1;
        bool canceled = false;
        timespec lastExecution = {0, 0};
        bool executing = false;

        timespec minRate;
        std::function<void()> taskExecutor;
    };
    class RepeatingTaskPool {
        public:
            RepeatingTaskPool(int numThreads) noexcept;
            ~RepeatingTaskPool() noexcept;

            bool execute(std::string name, std::function<void()> task, int amount, timespec minRate);
            bool execute(std::string name, std::function<void()> task, int amount = -1,const timespec* minRate = nullptr);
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