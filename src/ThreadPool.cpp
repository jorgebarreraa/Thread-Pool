#include "../include/ThreadPool.h"
#include <algorithm>
#include <windows.h>
#include <excpt.h>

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
    ThreadPool::ThreadPool(int numThreads) noexcept : minThreads(numThreads), maxThreads(numThreads) {
        inizalisizeThreads();
    }

    ThreadPool::~ThreadPool() noexcept {
        this->running = false;
        threadLock.execute([&]() {
            for (auto &thread : this->threads) {
                thread.cancel().join();
            }
        });
    }

    void ThreadPool::inizalisizeThreads() {
        this->running = true;
        threadLock.execute([&]() {
            while (threads.size() < this->minThreads) {
                auto thread = spawnNewThread();
                threads.push_back(thread);
                thread.execute().name("Thread #" + to_string(threads.size()));
            }
        });
    }

    Thread ThreadPool::spawnNewThread() {
        return Thread(THREAD_EXECUTE_LATER | THREAD_DETACHED | THREAD_SAVE_OPERATIONS, &ThreadPool::threadExecutor, this);
    }

    void ThreadPool::threadExecutor() {
        bool handling = false;
        try {
            while (this->running) {
                ThreadPoolTask task;
                {
                    unique_lock<mutex> lock(this->taskLock);
                    this->taskCond.wait(lock, [&](){ return !this->running || !this->tasks.empty(); });
                    if(!this->running) break;

                    task = std::move(this->tasks.front());
                    this->tasks.pop_front();
                }

                currentlyHandling++;
                handling = true;

                try {
                    task(); //Execute task
                } catch(const std::exception& ex){
                    std::cerr << "ThreadPool >> Having an exception while executing a task. (What: " << ex.what() << ")" << std::endl;
                } catch (...){
                    std::cerr << "ThreadPool >> Having an unknown exception while executing a task" << std::endl;
                }

                handling = false;
                currentlyHandling--;
            }
        } catch (const __cxxabiv1::__forced_unwind&) {
            this->threadDied();
            if(handling) currentlyHandling--;
            throw;
        }
    }

    void ThreadPool::threadDied() {
        if (!this->running) return;
        Thread threadHandle = nullptr;

        thread_id ownThread =
#ifndef WINDOWS
        pthread_self();
#else
        GetCurrentThreadId();
#endif

        this->threadLock.lock();
        for (auto &elm : this->threads)
            if (elm == ownThread) threadHandle = elm;
        threads.erase(std::find(threads.begin(), threads.end(), threadHandle));
        this->threadLock.unlock();

        if (!threadHandle) {
            std::cerr << "Thread died without a handle!" << std::endl;
            return;
        }

        string name = threadHandle.name();
        Thread([&, name]() {
            //std::cout << "Thread: " << name << " died! Spawning new one" << std::endl;

            auto thread = spawnNewThread();
            this->threadLock.lock();
            this->threads.push_back(thread);
            this->threadLock.unlock();
            thread.execute().name(name + "#");
        }).detach();
    }

    bool ThreadPool::execute(const ThreadPoolTask& fn) {
        lock_guard<mutex> lock(this->taskLock);
        tasks.emplace_back(fn);
        this->taskCond.notify_one();
        return true;
    }

    bool ThreadPool::waitFor(timespec timeout) {
        return waitFor(&timeout);
    }

    bool ThreadPool::waitFor(const timespec *timeout, timespec *delay) {
        timespec startTime{};
        clock_gettime(CLOCK_REALTIME, &startTime);

        timespec currentTime{};
        while (true) {
            taskLock.lock();
            if (this->tasks.empty() && this->currentlyHandling == 0) {
                taskLock.unlock();
                if (delay) {
                    clock_gettime(CLOCK_REALTIME, &currentTime);
                    *delay = currentTime - startTime;
                }
                return true;
            }
            taskLock.unlock();

            if (timeout) {
                clock_gettime(CLOCK_REALTIME, &currentTime);
                if ((currentTime - startTime) > *timeout) return false;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }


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

        RepeatingTask *rTask = new RepeatingTask;
        rTask->name = name;
        rTask->amount = amount;
        rTask->runsLeft = amount;
        rTask->minRate = minRate ? timespec{minRate->tv_sec, minRate->tv_nsec} : timespec{0, 0};
        rTask->task = task;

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
        RepeatingTask *rtask = nullptr;
        for (auto it = this->tasks.begin(); it != this->tasks.end(); it++) {
            if ((*it)->name.compare(name) == 0) {
                rtask = *it;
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

    int RepeatingTaskPool::getTaskCount() {
        return getTasks().size();
    }

    std::vector<RepeatingTask *> RepeatingTaskPool::getTasks() {
        vector<RepeatingTask *> out;
        pthread_mutex_lock(&taskLock);
        for (auto it = this->tasks.begin(); it != this->tasks.end(); it++) out.push_back(*it);
        pthread_mutex_unlock(&taskLock);
        return out;
    }

    int RepeatingTaskPool::getInfinityTaskCount() {
        return getInfinityTasks().size();
    }

    std::vector<RepeatingTask *> RepeatingTaskPool::getInfinityTasks() {
        vector<RepeatingTask *> out;
        pthread_mutex_lock(&taskLock);
        for (auto it = this->tasks.begin(); it != this->tasks.end(); it++) {
            if ((*it)->amount < 0)
                out.push_back(*it);
        }
        pthread_mutex_unlock(&taskLock);
        return out;
    }
}