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
        this->initializeThreads();
    }

	ThreadPool::ThreadPool(size_t min_thread, size_t max_thread, const std::string &thread_prefix) : thread_count(min_thread), max_thread_count(max_thread), min_thread_count(min_thread), thread_prefix(thread_prefix) {
        this->initializeThreads();
	}

    ThreadPool::~ThreadPool() {
        this->shutdown();
        {
            lock_guard<recursive_mutex> l(threadLock);
            for(const auto& thread : this->threads)
                thread->join();
            this->threads.clear();
        }
    }

    void ThreadPool::shutdown() {
        {
            lock_guard<mutex> lock(this->executorLock);
            if(!this->running) return;
            this->running = false;
            taskCond.notify_all();
        }

        {
            lock_guard<recursive_mutex> l(threadLock);
            for(const auto& thread : this->threads)
                thread->join();
            this->threads.clear();
        }
		this->tasks.clear();
		this->laterTasks.clear();
    }

    void ThreadPool::initializeThreads() {
        this->running = true;

        lock_guard<recursive_mutex> lock(threadLock);
        while (threads.size() < this->thread_count) {
            auto thread = spawnNewThread();
            thread->execute().name(this->thread_prefix + to_string(threads.size()));
            threads.push_back(std::move(thread));
        }
    }

    unique_ptr<Thread> ThreadPool::spawnNewThread() {
        return unique_ptr<Thread>(new Thread(THREAD_EXECUTE_LATER | THREAD_DETACHED | THREAD_SAVE_OPERATIONS, &ThreadPool::threadExecutor, this));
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
	    system_clock::time_point last_used = system_clock::now();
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
                        this->taskCond.wait_until(lock, execTimeout, [&](){ return !this->running || this->eraseThreads || !this->tasks.empty() || (execTimeout != this->nextExecute && this->nextExecute.time_since_epoch().count() > 0); });


                    if(!this->running) break;
                    if(this->eraseThreads) {
                        lock_guard<recursive_mutex> l(this->threadLock);

                        if(this->threads.size() > this->thread_count) {
                            thread_id ownThread = threads::self::id();
                            for(auto it = this->threads.begin(); it != this->threads.end(); it++) {
                                if(**it == ownThread) {
                                    this->threads.erase(it);
                                    break;
                                }
                            }
                            threads::self::detach();
	                        this->eraseThreads = this->threads.size() > this->thread_count;
							break;
                        }
                    }

                    if(!this->tasks.empty()) {
                        task = std::move(this->tasks.front());
                        this->tasks.pop_front();
                    } else {
                        bool hasFound = false;
                        for(const auto& entry : this->laterTasks){ //No reference cause we removing the client from the list!
                            if(entry->time_point <= system_clock::now()) {
                                task = entry->task;

                                auto found = find(this->laterTasks.begin(), this->laterTasks.end(), entry);
                                if(found == this->laterTasks.end()) {
                                    std::cerr << "Invalid later task found!" << std::endl;
                                } else {
                                    this->laterTasks.erase(found);
                                }

                                this->updateNextExecute();
                                this->taskCond.notify_one();
                                hasFound = true;
                                break;
                            }
                        }
                        if(!hasFound){
	                        if(system_clock::now() - last_used > minutes(1)) {
		                        if(this->thread_count > this->min_thread_count) {
			                        this->thread_count--;
			                        this->eraseThreads = true;
		                        }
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
	                last_used = system_clock::now();
                }

                {
                    lock_guard<mutex> lock(this->taskFinishLock);
                    this->taskFinishCond.notify_all();
                }
            }
        } catch(const std::exception& ex) {
            throw ex; /* as replacement for a may missing unwind handler */
        }
#ifndef WIN32
        catch (const __cxxabiv1::__forced_unwind&) {
            this->threadDied();
            throw;
        }
#endif
    }

    void ThreadPool::threadDied() {
        {
            lock_guard<mutex> lock(this->executorLock);
            if (!this->running) return;
        }

        std::string name;
        thread_id ownThread =
#ifndef WINDOWS
        pthread_self();
#else
        GetCurrentThreadId();
#endif

        {
            bool found = false;
            lock_guard<recursive_mutex> lock(this->threadLock);
            for(auto it = this->threads.begin(); it != this->threads.end(); it++) {
                if(**it == ownThread) {
                    name = (*it)->name();
                    this->threads.erase(it);
                    found = true;
                    break;
                }
            }
            if(!found) {
                cerr << "[ThreadPool] A thread died without a valid thread handle!" << endl;
            }
        }
        //std::cout << "Thread: " << name << " died! Recreating this one" << std::endl;
        auto thread = spawnNewThread();
        thread->name(name).execute();
        this->threadLock.lock();
        this->threads.push_back(std::move(thread));
        this->threadLock.unlock();
    }

    bool ThreadPool::execute(const ThreadPoolTask& fn) {
        lock_guard<mutex> lock(this->executorLock);
        tasks.push_back(fn);
        this->taskCond.notify_one();

	    if(this->handingCount + this->tasks.size() > this->thread_count)
		    this->increaseThreads(1);
        return true;
    }

    tracking_id ThreadPool::executeLater(const ThreadPoolTask& task, const std::chrono::system_clock::time_point& tp) {
        auto ltask = unique_ptr<impl::LaterTask>(new impl::LaterTask{task, tp});
        auto id = reinterpret_cast<tracking_id>(ltask.get());

        {
            lock_guard<mutex> lock(this->executorLock);
            this->laterTasks.push_back(std::move(ltask));
            this->updateNextExecute();
            this->taskCond.notify_one();
        }
        this->updateThreadCount();
        return id;
    }

    bool ThreadPool::cancelExecute(tracking_id ptr) {
        auto task = reinterpret_cast<impl::LaterTask *>(ptr);

        lock_guard<mutex> lock(this->executorLock);
		unique_ptr<impl::LaterTask> task_lock;
        for(auto it = this->laterTasks.begin(); it != this->laterTasks.end(); it++) {
            if(it->get() == task) {
                task_lock = std::move(*it);
                this->laterTasks.erase(it);
                break;
            }
        }
        if(!task_lock) return false;

        this->updateNextExecute();
        this->taskCond.notify_one(); //I guess we don't need this but i don't care :)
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
		lock_guard<recursive_mutex> lock(threadLock);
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
        lock_guard<recursive_mutex> lock(this->threadLock);
        return this->threads.size();
    }

    size_t ThreadPool::increaseThreads(size_t num) {
        lock_guard<recursive_mutex> lock(this->threadLock);
        this->thread_count += num;
	    if(this->thread_count > this->max_thread_count)
		    this->thread_count = this->max_thread_count;
	    this->eraseThreads = false;
        this->initializeThreads();
        return this->thread_count;
    }

    size_t ThreadPool::decreaseThreads(size_t num) {
        lock_guard<recursive_mutex> lock(this->threadLock);
        if(num > this->thread_count) this->thread_count = 0;
        else this->thread_count -= num;
	    if(this->thread_count < min_thread_count)
		    this->thread_count = min_thread_count;

        this->eraseThreads = true;
	    {
		    this->taskCond.notify_all();
	    }
        return this->thread_count;
    }

	void ThreadPool::setThreads(size_t min, size_t max) {
		lock_guard<recursive_mutex> lock(this->threadLock);
		this->min_thread_count = min;
		this->max_thread_count = max;
		this->updateThreadCount();
	}

    size_t ThreadPool::setThreads(size_t num) {
        lock_guard<recursive_mutex> lock(this->threadLock);
		this->min_thread_count = num;
		this->max_thread_count = num;
        if(num > this->thread_count) this->increaseThreads(num - this->thread_count);
        else if(num < this->thread_count) this->decreaseThreads(this->thread_count - num);
        return this->thread_count;
    }

}