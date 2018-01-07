#include "../include/ThreadPool.h"
#include <algorithm>

#ifdef WINDOWS
    #include <windows.h>
    #include <excpt.h>
#endif

using namespace std;
using namespace std::chrono;

inline timespec operator-(timespec &a, timespec &b) {
    timespec out{};
    if (a.tv_nsec < b.tv_nsec) {
        a.tv_nsec += 1000 * 1000 * 1000;
        a.tv_sec -= 1;
    }
    out.tv_sec = a.tv_sec - b.tv_sec;
    out.tv_nsec = a.tv_nsec - b.tv_nsec;
    return out;
}

inline bool operator>(const timespec &a, const timespec &b) {
    if (a.tv_sec > b.tv_sec) return true;
    return a.tv_nsec > b.tv_nsec;
}

namespace threads {
    ThreadPool::ThreadPool(int numThreads) : minThreads(numThreads), maxThreads(numThreads) {
        initializeThreads();
    }

    ThreadPool::~ThreadPool() {
        shutdown();
    }

    void ThreadPool::shutdown() {
        {
            lock_guard<mutex> lock(this->executorLock);
            if(this->running) return;
            this->running = false;
            taskCond.notify_all();
        }

        {
            lock_guard<threads::Mutex> l(threadLock);
            for(auto thread : this->threads){
                thread->join();
                delete thread;
            }
            this->threads.clear();
        }
    }

    void ThreadPool::initializeThreads() {
        this->running = true;
        threadLock.execute([&]() {
            while (threads.size() < this->minThreads) {
                auto thread = spawnNewThread();
                threads.push_back(thread);
                thread->execute().name("Thread #" + to_string(threads.size()));
            }
        });
    }

    Thread* ThreadPool::spawnNewThread() {
        return new Thread(THREAD_EXECUTE_LATER | THREAD_DETACHED | THREAD_SAVE_OPERATIONS, &ThreadPool::threadExecutor, this);
    }

    class WorkingHandler {
        public:
            WorkingHandler(std::mutex &mutex, size_t &counter) : mutex(mutex), counter(counter) {
                mutex.lock();
                counter++;
                mutex.unlock();
            }

            ~WorkingHandler(){
                mutex.lock();
                counter--;
                mutex.unlock();
            }
        private:
            std::mutex& mutex;
            size_t& counter;
    };

    void ThreadPool::threadExecutor() {
        try {
            { //Notify everything because this could be a respawned thread (after a forced_unwind)
                lock_guard<mutex> lock(this->taskFinishLock);
                this->taskFinishCond.notify_all();
            }

            while (this->running) {
                ThreadPoolTask task;
                {
                    unique_lock<mutex> lock(this->executorLock);
                    this->taskCond.wait(lock, [&](){ return !this->running || !this->tasks.empty(); });
                    if(!this->running) break;

                    task = std::move(this->tasks.front());
                    this->tasks.pop_front();
                }

                {
                    WorkingHandler worker(this->handleCountLock, this->handingCount);
                    try {
                        task(); //Execute task
                    } catch (const __cxxabiv1::__forced_unwind&) {
                        throw;
                    } catch(const std::exception& ex) {
                        std::cerr << "ThreadPool >> Having an exception while executing a task. (What: " << ex.what() << ")" << std::endl;
                    } catch (...){
                        std::cerr << "ThreadPool >> Having an unknown exception while executing a task" << std::endl;
                    }
                }

                {
                    lock_guard<mutex> lock(this->taskFinishLock);
                    this->taskFinishCond.notify_all();
                }
            }
        } catch (const __cxxabiv1::__forced_unwind&) {
            this->threadDied();
            throw;
        }
    }

    void ThreadPool::threadDied() {
        {
            lock_guard<mutex> lock(this->executorLock);
            if (!this->running) return;
        }

        Thread* threadHandle = nullptr;

        thread_id ownThread =
#ifndef WINDOWS
        pthread_self();
#else
        GetCurrentThreadId();
#endif

        this->threadLock.lock();
        for (auto &elm : this->threads)
            if (*elm == ownThread) threadHandle = elm;
        threads.erase(std::find(threads.begin(), threads.end(), threadHandle));
        this->threadLock.unlock();

        if (!threadHandle) {
            std::cerr << "Thread died without a handle!" << std::endl;
            return;
        }
        string name = threadHandle->name();
        //std::cout << "Thread: " << name << " died! Recreating this one" << std::endl;
        auto thread = spawnNewThread();
        this->threadLock.lock();
        this->threads.push_back(thread);
        this->threadLock.unlock();
        thread->name(name).execute();
    }

    bool ThreadPool::execute(const ThreadPoolTask& fn) {
        lock_guard<mutex> lock(this->executorLock);
        tasks.push_back(fn);
        this->taskCond.notify_one();
        return true;
    }

    bool ThreadPool::wait_for(std::chrono::time_point<std::chrono::system_clock> until) {
        if(until.time_since_epoch().count() != 0) {
            unique_lock<mutex> lock(this->taskFinishLock);
            return this->taskFinishCond.wait_until(lock, until, [&](){
                lock_guard<mutex> l(this->executorLock);
                if(!this->running) return true;

                lock_guard<mutex> l2(this->handleCountLock);
                return this->tasks.empty() && this->handingCount == 0;
            });
        } else {
            unique_lock<mutex> lock(this->taskFinishLock);
            this->taskFinishCond.wait(lock, [&](){
                lock_guard<mutex> l(this->executorLock);
                if(!this->running) return true;

                lock_guard<mutex> l2(this->handleCountLock);
                return this->tasks.empty() && this->handingCount == 0;
            });
            return true;
        }
    }

    size_t ThreadPool::executingTasks() {
        lock_guard<mutex> l(this->handleCountLock);
        return this->handingCount;
    }

    size_t ThreadPool::executingThreads() {
        lock_guard<mutex> l(this->executorLock);
        return this->threads.size();
    }

    size_t ThreadPool::waitingTasks() {
        lock_guard<mutex> l(this->executorLock);
        return this->tasks.size();
    }

    /**
     * Repeating thread pool
     */
/*
    RepeatingTaskPool::RepeatingTaskPool(int numThreads) noexcept : pool(nullptr), running(true) {
        pool = new ThreadPool(numThreads);
        this->invokerTaskHandle = new pthread_t;
        pthread_create(this->invokerTaskHandle, nullptr, RepeatingTaskPool::invokerTask, this);
    }

    RepeatingTaskPool::~RepeatingTaskPool() noexcept {
        this->running = false;
        if (this->pool) {
            delete this->pool;
            this->pool = nullptr;
        }
        if (this->invokerTaskHandle) {
            pthread_cancel(*this->invokerTaskHandle);
            pthread_join(*invokerTaskHandle, nullptr);
            invokerTaskHandle = nullptr;
        }
    }

    void *RepeatingTaskPool::invokerTask(void *ptrPool) {
        auto pool = (RepeatingTaskPool *) ptrPool;
        timespec currentTime{};

        while (pool && pool->running) {
            clock_gettime(CLOCK_REALTIME, &currentTime);

            pthread_mutex_lock(&pool->taskLock);
            for (auto it = pool->tasks.begin(); it != pool->tasks.end(); it++) {
                if (!(*it)->executing && !(*it)->canceled && ((*it)->minRate.tv_sec != 0 || (*it)->minRate.tv_nsec != 0)) {
                    if ((currentTime - (*it)->lastExecution) > (*it)->minRate) {
                        (*it)->lastExecution = currentTime;
                        (*it)->executing = true;
                        pool->pool->execute((*it)->taskExecutor);
                    }
                }
            }
            pthread_mutex_unlock(&pool->taskLock);
            std::this_thread::sleep_for(std::chrono::nanoseconds(50));
        }
        return nullptr;
    }

    bool RepeatingTaskPool::execute(string taskName, const function<void()> &task, duration<system_clock> delay) {
        {
            lock_guard<mutex> (this->taskLock);
        }
    }


    bool RepeatingTaskPool::execute(std::string name, std::function<void()> task, int amount, timespec minRate) {
        return execute(name, task, amount, &minRate);
    }

    bool RepeatingTaskPool::execute(std::string name, std::function<void()> task, int amount, const timespec *minRate) {
        pthread_mutex_lock(&taskLock);
        for (auto it = this->tasks.begin(); it != this->tasks.end(); it++) {
            if ((*it)->name.compare(name) == 0) {
                pthread_mutex_unlock(&taskLock);
                return false;
            }
        }

        auto rTask = new impl::RepeatingTask;
        rTask->name = name;
        rTask->amount = amount;
        rTask->runsLeft = amount;
        rTask->minRate = minRate ? timespec{minRate->tv_sec, minRate->tv_nsec} : timespec{0, 0};
        rTask->task = std::move(task);

        rTask->taskExecutor = [&, rTask]() {
            if (rTask->canceled || !this->running) {
                rTask->executing = false;
                delete rTask;
                return;
            }
            if (!rTask->executing) return;

            bool removeTaskAndDelete = false;
            try {
                rTask->task();
                if (rTask->amount > 0) {
                    if (rTask->runsLeft > 0) {
                        rTask->runsLeft--;
                    } else {
                        removeTaskAndDelete = true;
                    }
                }
                if (!removeTaskAndDelete) {
                    if (rTask->minRate.tv_sec == 0 && rTask->minRate.tv_nsec == 0) { //Directly executing
                        clock_gettime(CLOCK_REALTIME, &rTask->lastExecution);
                        rTask->executing = true;
                        pool->execute(rTask->taskExecutor);
                        return;
                    }
                }
            } catch (std::exception &ex) {
                std::cerr << "Cant run repeating task (" << ex.what() << ")" << std::endl;
                removeTaskAndDelete = true;
            } catch (...) {
                std::cerr << "Cant run repeating task" << std::endl;
                removeTaskAndDelete = true;
            }

            if (removeTaskAndDelete) {
                pthread_mutex_lock(&this->taskLock);
                auto f = std::find(this->tasks.begin(), this->tasks.end(), rTask);
                if (f != this->tasks.end())
                    this->tasks.erase(std::find(this->tasks.begin(), this->tasks.end(), rTask));
                pthread_mutex_unlock(&this->taskLock);
                rTask->canceled = true;
                rTask->executing = false;
                delete rTask;
                return;
            }
            rTask->executing = false;
        };
        clock_gettime(CLOCK_REALTIME, &rTask->lastExecution);
        rTask->executing = true;
        pool->execute(rTask->taskExecutor);
        tasks.push_back(rTask);
        pthread_mutex_unlock(&taskLock);

        return true;
    }

    bool RepeatingTaskPool::cancelTask(std::string name) {
        pthread_mutex_lock(&taskLock);
        impl::RepeatingTask *rtask = nullptr;
        for (auto& task : this->tasks) {
            if (task->name == name) {
                rtask = task;
                break;
            }
        }
        if (!rtask || rtask->canceled) {
            pthread_mutex_unlock(&taskLock);
            return false;
        }

        tasks.erase(std::find(tasks.begin(), tasks.end(), rtask));
        rtask->canceled = true;
        pthread_mutex_unlock(&taskLock);
        return true;
    }

    size_t RepeatingTaskPool::getTaskCount() {
        return getTasks().size();
    }

    std::vector<impl::RepeatingTask *> RepeatingTaskPool::getTasks() {
        vector<impl::RepeatingTask *> out;
        pthread_mutex_lock(&taskLock);
        for (auto& task : this->tasks) out.push_back(task);
        pthread_mutex_unlock(&taskLock);
        return out;
    }

    size_t RepeatingTaskPool::getInfinityTaskCount() {
        return getInfinityTasks().size();
    }

    std::vector<impl::RepeatingTask *> RepeatingTaskPool::getInfinityTasks() {
        vector<impl::RepeatingTask *> out;
        pthread_mutex_lock(&taskLock);
        for(auto& task : this->tasks) {
            if (task->amount < 0)
                out.push_back(task);
        }
        pthread_mutex_unlock(&taskLock);
        return out;
    }
    */
}