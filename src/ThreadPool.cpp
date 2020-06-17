#include "../include/ThreadPool.h"
#include "../include/ThreadHelper.h"
#include <algorithm>
#include <utility>
#include <cassert>
#include <iostream>

#ifdef WINDOWS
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
    ThreadPool::ThreadPool(size_t numThreads, std::string  thread_prefix) : thread_count(numThreads), max_thread_count(numThreads), min_thread_count(numThreads), thread_prefix(std::move(thread_prefix)) {
        this->initializeThreads();
    }

	ThreadPool::ThreadPool(size_t min_thread, size_t max_thread, std::string thread_prefix) : thread_count(min_thread), max_thread_count(max_thread), min_thread_count(min_thread), thread_prefix(std::move(thread_prefix)) {
        this->initializeThreads();
	}

    ThreadPool::~ThreadPool() {
        this->shutdown();
    }

    void ThreadPool::shutdown() {
        {
        	/* We need here the task lock because else we might get in trouble wit the eraseThreads variable */
            lock_guard<mutex> lock{this->task_lock};
            if(!this->running) return;

            this->eraseThreads = false;
            this->running = false;
            task_cv.notify_all();
        }

	    {
		    lock_guard<recursive_mutex> l{this->threadLock};
		    for(auto& thread : this->threads)
			    threads::save_join(thread);

		    this->threads.clear();
	    }

	    {
		    lock_guard lock{this->task_lock};
		    auto head = this->task_list_head;
		    while(head) {
		    	auto task = head;
		    	head = head->next;
		    	delete task;
		    }

		    this->task_list_head = nullptr;
		    this->task_list_tail_now = nullptr;
		    this->task_count = 0;
	    }
    }

    void ThreadPool::initializeThreads() {
        this->running = true;

        lock_guard<recursive_mutex> lock{this->threadLock};
        while (threads.size() < this->thread_count) {
            try {
                std::thread thread{std::bind(&ThreadPool::threadExecutor, this)};
                threads::name(thread, this->thread_prefix + to_string(threads.size()));
                threads.push_back(std::move(thread));
            } catch (std::exception& ex) {
                std::cerr << "[CRITICAL] Failed to spawn thread pool thread! Spawned " << threads.size() << " of " << this->thread_count << ". Aborting spawning." << std::endl;
                break;
            }
        }
    }

    void ThreadPool::threadExecutor() {
	    chrono::system_clock::time_point now{};
	    bool unregister_self{false};

	    impl::PoolTask* waiting_task{nullptr};
	    auto cv_predicate = [&]{
		    return this->task_list_head != waiting_task || !this->running || this->eraseThreads;
	    };
		while(true) {
			unique_lock t_lock{this->task_lock};
			if(unregister_self) {
				//We've finished a task
				if(this->trigger_finish_cv > 0)
					this->finish_cv.notify_all();
				unregister_self = false;
			}
			now = chrono::system_clock::now() + chrono::microseconds{5}; /* pretend that we're needing 5us for our logic */
			if(!this->task_list_tail_now && this->task_list_head) {
				/* Wait for the next task to be done */
				auto next = this->task_list_head;
				if(next->time_point > now) {
					this->executor_waiting++;
					waiting_task = next;
					std::chrono::system_clock::time_point next_timestamp{next->time_point}; /* needs to be copied in case the next task gets deleted */
					this->task_cv.wait_until(t_lock, next_timestamp, cv_predicate);
					this->executor_waiting--;
					now = chrono::system_clock::now();
				}
			} else {
				if(!this->task_list_head) {
					/* No tasks left */
					static chrono::seconds thread_timeout{5};
					waiting_task = nullptr;

					this->executor_waiting++;
					if(!this->task_cv.wait_for(t_lock, thread_timeout, cv_predicate))
						unregister_self = true;
					this->executor_waiting--;
					now = chrono::system_clock::now();
				}
			}

			if(!this->running)
				break;

			if(unregister_self || this->eraseThreads) {
				lock_guard thread_lock{this->threadLock};
				if(this->threads.size() > this->min_thread_count) {
					auto this_id = this_thread::get_id();
					std::thread this_thread{};
					auto index = std::find_if(this->threads.begin(), this->threads.end(), [this_id](const std::thread& t) { return t.get_id() == this_id; });
					if(index == this->threads.end()) {
						cerr << "Missing own thread within thread pool!" << endl;
					} else {
						this_thread = std::move(*index);
						this->threads.erase(index);
					}

					/* resources will be freed */
					this_thread.detach();
					break;
				}

				unregister_self = false;
			}

			if(!this->task_list_head) //If we've no head then we got some kind of wakeup call
				continue;

			auto task = this->task_list_head;
			if(task->time_point > now)
				continue; //We're not yet ready to schedule this task

			this->task_count--;
			this->task_list_head = task->next;
			if(task == this->task_list_tail_now) {
				if(task->next && task->next->time_point.time_since_epoch().count() == 0)
					this->task_list_tail_now = task->next;
				else
					this->task_list_tail_now = nullptr;
			}

			t_lock.unlock();

			task->task();
			delete task;

			unregister_self = true; /* We've finished a task. Notify everyone for task finish if they want */
		}
    }

    bool ThreadPool::execute(const ThreadPoolTask& fn) {
    	static chrono::system_clock::time_point _now{};
	    {
		    auto task = new impl::PoolTask{nullptr, fn, _now};

		    std::lock_guard lock{this->task_lock};
		    if(!this->task_list_head) {
		    	/* no tasks at all, creating new queue */
		    	assert(this->task_count == 0);

		    	this->task_list_head = task;
		    	this->task_list_tail_now = task;
		    } else if(this->task_list_tail_now) {
		    	/* appending to the "now" tasks */
				task->next = this->task_list_tail_now->next;
			    this->task_list_tail_now->next = task;
			    this->task_list_tail_now = task;
		    } else {
		    	/* prepending to the timed tasks */
			    task->next = this->task_list_head;

			    this->task_list_head = task;
			    this->task_list_tail_now = task;
		    }
		    this->task_count++;

		    if(this->executor_waiting == 0)
			    this->increaseThreads(1);
	    }
        this->task_cv.notify_one(); /* let somebody execute that job! */
        return true;
    }

    tracking_id ThreadPool::executeLater(const ThreadPoolTask& fn, const std::chrono::system_clock::time_point& tp) {
	    auto task = new impl::PoolTask{nullptr, fn, tp};
	    {
		    std::lock_guard lock{this->task_lock};
		    if(!this->task_list_head) {
			    /* no tasks at all, creating new queue */
			    assert(this->task_count == 0);
			    assert(this->task_list_tail_now == nullptr);

			    this->task_list_head = task;
		    } else {
		    	/* get the right spot for the task and append it */
		    	auto head = this->task_list_tail_now ? this->task_list_tail_now : this->task_list_head;
		    	if(head->time_point > tp) {
		    		assert(!this->task_list_tail_now || tp.time_since_epoch().count() == 0); /* now tasks have a timepoint of zero */
		    		task->next = this->task_list_head;
				    this->task_list_head = task;
		    	} else {
				    while(head->next && head->next->time_point < tp)
					    head = head->next;

				    task->next = head->next;
				    head->next = task;
		    	}
		    }
		    this->task_count++;
	    }
	    //FIXME: What if we have this queue: T1, T2, T3. We've somebody waiting for T1 and T3. T1 get scheduled and needs long. Nobody is waiting for 2!
	    //"Hot fix": Let update everbody
	    this->task_cv.notify_all(); /* let somebody wait that job! */

        auto id = reinterpret_cast<tracking_id>(task);
        this->updateThreadCount();
        return id;
    }

    bool ThreadPool::cancelExecute(tracking_id ptr) {
        auto task = reinterpret_cast<impl::PoolTask *>(ptr);

        lock_guard<mutex> lock(this->task_lock);
	    impl::PoolTask* head{nullptr}, *prv_head{nullptr};
	    if(this->task_list_tail_now) {
	    	prv_head = this->task_list_tail_now;
	    	head = prv_head->next;
	    } else if(this->task_list_head) {
	    	head = this->task_list_head;
	    }
	    while(head && head != task) {
			prv_head = head;
		    head = head->next;
	    }
	    if(!head) return false; /* task not found */
	    if(prv_head) {
	    	prv_head->next = head->next;
	    } else {
	    	this->task_list_head = head->next;
	    }

	    this->task_count--;
	    delete head;
        this->task_cv.notify_all(); /* ensure somebody listens for the new update */
        return true;
    }

	void ThreadPool::updateThreadCount() {
    	lock_guard t_lock{this->task_lock};
    	if(this->task_count > this->threads.size())
		    this->increaseThreads(this->task_count - this->threads.size());
	}

    bool ThreadPool::wait_for(const std::chrono::system_clock::time_point& until) {
        if(until.time_since_epoch().count() != 0) {
            unique_lock<mutex> lock(this->task_lock);
            this->trigger_finish_cv++;
            auto state = this->finish_cv.wait_until(lock, until, [&]{
            	return this->task_list_head == nullptr && this->threads.size() == this->executor_waiting;
            });
            this->trigger_finish_cv--;
            return state;
        } else {
	        unique_lock<mutex> lock(this->task_lock);
	        this->trigger_finish_cv++;
	        this->finish_cv.wait(lock, [&]{
		        return this->task_list_head == nullptr && this->threads.size() == this->executor_waiting;
	        });
	        this->trigger_finish_cv--;
	        return true;
        }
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
        this->task_cv.notify_all();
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