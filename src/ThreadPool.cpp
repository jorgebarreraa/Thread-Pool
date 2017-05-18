//
// Created by wolverindev on 03.05.17.
//

#include "../include/ThreadPool.h"
#include <unistd.h>
#include <iostream>
#include <algorithm>

using namespace std;

inline timespec operator-(timespec& a, timespec& b){
    timespec out;
    if(a.tv_nsec < b.tv_nsec){
        a.tv_nsec += 1000 * 1000 * 1000;
        a.tv_sec -= 1;
    }
    out.tv_sec = a.tv_sec - b.tv_sec;
    out.tv_nsec = a.tv_nsec - b.tv_nsec;
    return out;
}

inline bool operator>(const timespec& a,const timespec& b){
    if(a.tv_sec > b.tv_sec) return true;
    if(a.tv_nsec > b.tv_nsec) return true;
    return false;
}

namespace threads {
    ThreadPool::ThreadPool(int numThreads) noexcept : minThreads(numThreads), maxThreads(numThreads) {
        inizalisizeThreads();
    }

    ThreadPool::~ThreadPool() noexcept {
        this->running = false;
        pthread_mutex_lock(&threadLock);
        auto joinTimeout = timespec{0, 1000};
        for(auto it = this->threads.begin(); it != this->threads.end(); it++)
            pthread_timedjoin_np(*it, nullptr, &joinTimeout);
        pthread_mutex_unlock(&threadLock);
    }

    void ThreadPool::inizalisizeThreads() {
        this->running = true;
        pthread_mutex_lock(&threadLock);
        while(threads.size() < this->minThreads){
            pthread_t handle;
            pthread_create(&handle, nullptr, ThreadPool::threadExecutor, this);
            pthread_detach(handle);
            threads.push_back(std::move(handle));
        }
        pthread_mutex_unlock(&threadLock);
    }

    void ThreadPool::threadExecutor() {
        if(!this) return;
        bool handledTask = false;
        while(this->running){
            if(pthread_mutex_trylock(&this->taskLock) != 0){
                usleep(250);
                continue;
            }
            if(handledTask) currentlyHandling--;

            if(this->left.empty()){
                pthread_mutex_unlock(&this->taskLock);
                usleep(50);
                continue;
            }

            auto& task = this->left.front();
            this->left.pop_front();
            currentlyHandling++;
            pthread_mutex_unlock(&this->taskLock);

            try {
                task(); //Execute task
            }catch(...){
                std::cerr << "Cant run function!" << std::endl;
            }
            handledTask = true;
        }
    }

    bool ThreadPool::execute(std::function<void()> fn) {
        pthread_mutex_lock(&this->taskLock);
        this->left.push_back(std::move(fn));
        pthread_mutex_unlock(&this->taskLock);
        return true;
    }

    bool ThreadPool::waitFor(timespec timeout) {
        return waitFor(&timeout);
    }

    bool ThreadPool::waitFor(const timespec *timeout, timespec *delay) {
        timespec startTime;
        clock_gettime(CLOCK_REALTIME, &startTime);

        timespec currentTime;
        while(true){
            pthread_mutex_lock(&this->taskLock);
            if(this->left.empty() && this->currentlyHandling == 0){
                pthread_mutex_unlock(&this->taskLock);
                if(delay){
                    clock_gettime(CLOCK_REALTIME, &currentTime);
                    *delay = currentTime - startTime;
                }
                return true;
            }
            pthread_mutex_unlock(&this->taskLock);

            if(timeout){
                clock_gettime(CLOCK_REALTIME, &currentTime);
                if((currentTime - startTime) > *timeout) return false;
            }

            usleep(1000);
        }
    }


    RepeatingTaskPool::RepeatingTaskPool(int numThreads) noexcept : pool(nullptr), running(true) {
        pool = new ThreadPool(numThreads);
        this->invokerTaskHandle = new pthread_t;
        pthread_create(this->invokerTaskHandle, nullptr, RepeatingTaskPool::invokerTask, this);
    }

    RepeatingTaskPool::~RepeatingTaskPool() noexcept {
        this->running = false;
        if(this->pool){
            delete this->pool;
            this->pool = nullptr;
        }
        if(this->invokerTaskHandle){
            pthread_cancel(*this->invokerTaskHandle);
            pthread_join(*invokerTaskHandle, nullptr);
            invokerTaskHandle = nullptr;
        }
    }

    void* RepeatingTaskPool::invokerTask(void *ptrPool) {
        RepeatingTaskPool* pool = (RepeatingTaskPool*) ptrPool;
        timespec currentTime;

        while(pool && pool->running){
            clock_gettime(CLOCK_REALTIME, &currentTime);

            pthread_mutex_lock(&pool->taskLock);
            for(auto it = pool->tasks.begin(); it != pool->tasks.end(); it++){
                if(!(*it)->executing && !(*it)->canceled && ((*it)->minRate.tv_sec != 0 || (*it)->minRate.tv_nsec != 0)){
                    if((currentTime - (*it)->lastExecution) > (*it)->minRate){
                        (*it)->lastExecution = currentTime;
                        (*it)->executing = true;
                        pool->pool->execute((*it)->taskExecutor);
                    }
                }
            }
            pthread_mutex_unlock(&pool->taskLock);
            usleep(50);
        }
        return nullptr;
    }

    bool RepeatingTaskPool::execute(std::string name, std::function<void()> task, int amount, timespec minRate) {
        return execute(name, task, amount, &minRate);
    }

    bool RepeatingTaskPool::execute(std::string name, std::function<void()> task, int amount,const timespec* minRate) {
        pthread_mutex_lock(&taskLock);
        for(auto it = this->tasks.begin(); it != this->tasks.end(); it++){
            if((*it)->name.compare(name) == 0){
                pthread_mutex_unlock(&taskLock);
                return false;
            }
        }

        RepeatingTask* rTask = new RepeatingTask;
        rTask->name = name;
        rTask->amount = amount;
        rTask->runsLeft = amount;
        rTask->minRate = minRate ? timespec{minRate->tv_sec, minRate->tv_nsec} : timespec{0, 0};
        rTask->task = task;

        rTask->taskExecutor = [&, rTask](){
            if(rTask->canceled){
                rTask->executing = false;
                delete rTask;
                return;
            }

            bool removeTaskAndDelete = false;
            try {
                rTask->task();
                if(rTask->amount > 0){
                    if(rTask->runsLeft > 0){
                        rTask->runsLeft--;
                    } else {
                        removeTaskAndDelete = true;
                    }
                }
                if(rTask->minRate.tv_sec == 0 && rTask->minRate.tv_nsec == 0){ //Directly executing
                    clock_gettime(CLOCK_REALTIME, &rTask->lastExecution);
                    pool->execute(rTask->taskExecutor);
                }
            }catch(std::exception& ex){
                std::cerr << "Cant run repeating task (" << ex.what() << ")" << std::endl;
                removeTaskAndDelete = true;
            }catch(...){
                std::cerr << "Cant run repeating task" << std::endl;
                removeTaskAndDelete = true;
            }

            if(removeTaskAndDelete){
                pthread_mutex_lock(&this->taskLock);
                auto f = std::find(this->tasks.begin(), this->tasks.end(), rTask);
                if(f != this->tasks.end())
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
        RepeatingTask* rtask = nullptr;
        for(auto it = this->tasks.begin(); it != this->tasks.end(); it++){
            if((*it)->name.compare(name) == 0){
                rtask = *it;
                break;
            }
        }
        if(!rtask || rtask->canceled){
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

    std::vector<RepeatingTask*> RepeatingTaskPool::getTasks() {
        vector<RepeatingTask*> out;
        pthread_mutex_lock(&taskLock);
        for(auto it = this->tasks.begin(); it != this->tasks.end(); it++) out.push_back(*it);
        pthread_mutex_unlock(&taskLock);
        return out;
    }

    int RepeatingTaskPool::getInfinityTaskCount() {
        return getInfinityTasks().size();
    }

    std::vector<RepeatingTask*> RepeatingTaskPool::getInfinityTasks() {
        vector<RepeatingTask*> out;
        pthread_mutex_lock(&taskLock);
        for(auto it = this->tasks.begin(); it != this->tasks.end(); it++){
            if((*it)->amount < 0)
                out.push_back(*it);
        }
        pthread_mutex_unlock(&taskLock);
        return out;
    }
}