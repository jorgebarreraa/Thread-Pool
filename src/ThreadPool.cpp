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
    ThreadPool::ThreadPool(size_t numThreads, const std::string& thread_prefix) : thread_count(numThreads), max_thread_count(numThreads), min_thread_count(numThreads), thread_prefix(thread_prefix) {
        initializeThreads();
    }

	ThreadPool::ThreadPool(size_t min_thread, size_t max_thread, const std::string &thread_prefix) : thread_count(min_thread), max_thread_count(max_thread), min_thread_count(min_thread), thread_prefix(thread_prefix) {
		initializeThreads();
	}

    ThreadPool::~ThreadPool() {
        shutdown();
    }

    void ThreadPool::shutdown() {
        {
            lock_guard<mutex> lock(this->executorLock);
            if(!this->running) return;
            this->running = false;
            taskCond.notify_all();
        }

        {
            lock_guard<threads::Mutex> l(threadLock);
            for(const auto& thread : this->threads){
                thread->join();
                delete thread;
            }
            this->threads.clear();
        }
    }

    void ThreadPool::initializeThreads() {
        this->running = true;

        threads::MutexLock lock(threadLock);
        while (threads.size() < this->thread_count) {
            auto thread = spawnNewThread();
            threads.push_back(thread);
            thread->execute().name(this->thread_prefix + to_string(threads.size()));
        }
    }

    Thread* ThreadPool::spawnNewThread() {
        return new Thread(THREAD_EXECUTE_LATER | THREAD_DETACHED | THREAD_SAVE_OPERATIONS, &ThreadPool::threadExecutor, this);
    }

    class WorkingHandler {
        public:
            WorkingHandler(std::mutex &mutex, size_t &counter) : mutex(mutex), counter(counter) {
                lock_guard<std::mutex> l(this->mutex);
                counter++;
            }

            ~WorkingHandler(){
                lock_guard<std::mutex> l(this->mutex);
                counter--;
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
                ThreadPoolTask task{};
                {
                    unique_lock<mutex> lock(this->executorLock);
                    system_clock::time_point execTimeout = this->nextExecute;
	                if(execTimeout.time_since_epoch().count() == 0)
		                execTimeout = system_clock::now() + minutes(1);

                    if(execTimeout > system_clock::now())
                        this->taskCond.wait_until(lock, execTimeout, [&](){ return !this->running || this->eraseThreads || !this->tasks.empty() || execTimeout != this->nextExecute; });


                    if(!this->running) break;
                    if(this->eraseThreads) {
                        threads::MutexLock l(this->threadLock);
                        if(this->threads.size() > this->thread_count) {
                            thread_id ownThread = pthread_self();
                            Thread* threadHandle = nullptr;
                            for (auto &elm : this->threads)
                                if (*elm == ownThread) threadHandle = elm;
                            threads.erase(std::find(threads.begin(), threads.end(), threadHandle));
	                        this->eraseThreads = this->threads.size() > this->thread_count;
                            break;
                        }
                    }

                    if(!this->tasks.empty()) {
                        task = std::move(this->tasks.front());
                        this->tasks.pop_front();
                    } else {
                        bool hasFound = false;
                        for(auto entry : this->laterTasks){ //No reference cause we removing the client from the list!
                            if(entry->time_point <= system_clock::now()) {
                                task = entry->task;

                                auto found = find(this->laterTasks.begin(), this->laterTasks.end(), entry);
                                if(found == this->laterTasks.end()) {
                                    std::cerr << "Invalid later task found!" << std::endl;
                                } else {
                                    this->laterTasks.erase(found);
                                    delete entry;
                                }

                                this->updateNextExecute();
                                this->taskCond.notify_one();
                                hasFound = true;
                                break;
                            }
                        }
                        if(!hasFound){
	                        if(this->thread_count > this->min_thread_count) {
								this->thread_count--;
		                        this->eraseThreads = true;
	                        }
                            this->updateNextExecute();
                            continue; //Continue loop (no tasks)
                        }
                    }
                }

                {
                    WorkingHandler worker(this->handleCountLock, this->handingCount);
                    try {
                        task(); //Execute task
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
        for (const auto &elm : this->threads)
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

	    if(this->handingCount + 1 >= this->threadCount())
		    this->increaseThreads(1);
        return true;
    }

    tracking_id ThreadPool::executeLater(const ThreadPoolTask& task, const std::chrono::system_clock::time_point& tp) {
        auto ltask = new impl::LaterTask{task, tp};
        lock_guard<mutex> lock(this->executorLock);
        this->laterTasks.push_back(ltask);
        this->updateNextExecute();
        this->taskCond.notify_one();
        return reinterpret_cast<tracking_id>(ltask);
    }

    bool ThreadPool::cancelExecute(tracking_id ptr) {
        auto task = reinterpret_cast<impl::LaterTask *>(ptr);

        lock_guard<mutex> lock(this->executorLock);
        auto found = std::find(this->laterTasks.begin(), this->laterTasks.end(), task);
        if(found == this->laterTasks.end()) return false;

        this->laterTasks.erase(found);
        this->updateNextExecute();
        this->taskCond.notify_one(); //I guess we don't need this but i don't care :)
        delete task;
        return true;
    }

    void ThreadPool::updateNextExecute() {
        time_point<system_clock> closest;
        for(const auto& entry : this->laterTasks)
            if(closest > entry->time_point || closest.time_since_epoch().count() == 0)
                closest = entry->time_point;
        this->nextExecute = closest.time_since_epoch().count() == 0 && !this->laterTasks.empty() ? system_clock::time_point() + seconds(1) : closest;
    }

	void ThreadPool::updateThreadCount() {
		threads::MutexLock lock(threadLock);
		if(this->laterTasks.size() > this->thread_count)
			this->increaseThreads(this->laterTasks.size() - this->thread_count);
	}

    bool ThreadPool::wait_for(std::chrono::time_point<std::chrono::system_clock> until) {
        if(until.time_since_epoch().count() != 0) {
            unique_lock<mutex> lock(this->taskFinishLock);
            return this->taskFinishCond.wait_until(lock, until, [&](){
                lock_guard<mutex> l(this->executorLock);
                if(!this->running) return true;

                lock_guard<mutex> l2(this->handleCountLock);
                return this->tasks.empty() && this->laterTasks.empty() && this->handingCount == 0;
            });
        } else {
            unique_lock<mutex> lock(this->taskFinishLock);
            this->taskFinishCond.wait(lock, [&](){
                lock_guard<mutex> l(this->executorLock);
                if(!this->running) return true;

                lock_guard<mutex> l2(this->handleCountLock);
                return this->tasks.empty() && this->laterTasks.empty() && this->handingCount == 0;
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

    size_t ThreadPool::threadCount() {
        threads::MutexLock lock(this->threadLock);
        return this->threads.size();
    }

    size_t ThreadPool::increaseThreads(size_t num) {
        threads::MutexLock lock(this->threadLock);
        this->thread_count += num;
	    if(this->thread_count > this->max_thread_count)
		    this->thread_count = this->max_thread_count;
        this->initializeThreads();
        return this->thread_count;
    }

    size_t ThreadPool::decreaseThreads(size_t num) {
        threads::MutexLock lock(this->threadLock);
        if(num > this->thread_count) this->thread_count = 0;
        else this->thread_count -= num;
	    if(this->thread_count < min_thread_count)
		    this->thread_count = min_thread_count;

        this->eraseThreads = true;
	    {
		    lock_guard<mutex> l(this->executorLock);
		    this->taskCond.notify_all();
	    }
        return this->thread_count;
    }

    size_t ThreadPool::setThreads(size_t num) {
        threads::MutexLock lock(this->threadLock);
        if(num > this->thread_count) this->increaseThreads(num - this->thread_count);
        else if(num < this->thread_count) this->decreaseThreads(this->thread_count - num);
        return this->thread_count;
    }
}