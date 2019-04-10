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
    Scheduler::Scheduler(size_t thread, const std::string& thread_prefix) : name(thread_prefix) {
        this->_executor = new ThreadPool(thread, thread_prefix);
    }

    Scheduler::~Scheduler() {
        delete this->_executor;
        this->_executor = nullptr;
    }

    SchedulingTask Scheduler::schedule(const std::string& name, const std::function<void()> &task, const std::chrono::microseconds& frequency, size_t circles) {
        lock_guard<recursive_mutex> lock(this->tasks_lock);
        if(this->task(name)) return SchedulingTask(nullptr); //Already exists

        SchedulingTask schedulingTask = make_shared<SchedulerTask>();

        schedulingTask->scheduler = this;
        schedulingTask->name = name;
        schedulingTask->circles = circles;
        schedulingTask->circlesLeft = circles;
        schedulingTask->executor = task;
        schedulingTask->current_task = 0;
        schedulingTask->frequency = frequency;
        schedulingTask->scheduled_execute = system_clock::now();
        weak_ptr<SchedulerTask> weak = schedulingTask;
        schedulingTask->warpedExecutor = [weak](){
            auto _this = weak.lock();
            if(!_this) return;

            lock_guard<recursive_mutex> _lock(_this->lock);
            try {
                auto current = system_clock::now();
                if(_this->scheduled_execute + _this->frequency * 2 < current) { //We dont want to speed up some things. So just drop all stuff which is behind 2 iterations
                    //TODO may notify errors?
                    _this->scheduled_execute = current;
                }
                _this->scheduled_execute = _this->scheduled_execute + _this->frequency;
                _this->executor();
                _this->current_task = 0;
            } catch (...) {
                if(_this->scheduler) _this->scheduler->executeTask(_this);
                throw;
            }
            if(_this->scheduler) _this->scheduler->executeTask(_this);
        };
        this->tasks_pending.push_back(schedulingTask);
        this->executeTask(schedulingTask);

        return schedulingTask;
    }

    void Scheduler::executeTask(const std::shared_ptr<SchedulerTask>& task) {
        lock_guard<recursive_mutex> lock(task->lock);

        if(task->current_task > 0){
            this->_executor->cancelExecute(task->current_task);
            task->current_task = 0;
        }

        if(task->circles > 0) {
            if(task->circlesLeft == 0){
                this->cancelTask(task->name);
                return;
            }
            task->circlesLeft--;
        }
        task->current_task = this->_executor->executeLater(task->warpedExecutor, task->scheduled_execute);
    }

    SchedulingTask Scheduler::task(const std::string& name) {
        lock_guard<recursive_mutex> lock(this->tasks_lock);
        for(const auto& entry : this->tasks_pending)
            if(entry->name == name) return entry;
        return nullptr;
    }

    bool Scheduler::cancelTask(const std::string& name) {
        std::shared_ptr<SchedulerTask> task;
        {
            lock_guard<recursive_mutex> lock(this->tasks_lock);
            for(const auto& entry : this->tasks_pending)
                if(entry->name == name) {
                    task = entry;
                    this->tasks_pending.erase(std::find(this->tasks_pending.begin(), this->tasks_pending.end(), entry));
                    break;
                }
            if(!task) return false;
        }
        lock_guard<recursive_mutex> lock(task->lock);
        if(task->current_task){
            this->_executor->cancelExecute(task->current_task);
            task->current_task = 0;
        }
        return true;
    }

    void Scheduler::shutdown() {
        lock_guard<recursive_mutex> lock(this->tasks_lock);
        this->tasks_pending.clear();
        this->_executor->shutdown();

    }
}