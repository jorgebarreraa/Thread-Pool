#pragma once

#include <pthread.h>
#include <iostream>
#include <functional>
#include <memory>
#include <cxxabi.h>
#include <cassert>
#include <mutex>

namespace threads {
    struct MutexData {
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        pthread_t threadId = 0;
        size_t lockCount = 0;
    };

    template<typename _Mutex>
    class lock_guard
    {
        public:
            typedef _Mutex mutex_type;

            explicit lock_guard(mutex_type& __m, bool lock = true) : _M_device(__m), lock(lock) { if(lock) _M_device.lock(); }
            explicit lock_guard(mutex_type* __m, bool lock = true) : _M_device(*__m), lock(lock) { if(!__m) this->lock = false; if(this->lock) _M_device.lock(); }
            ~lock_guard() { if(lock) _M_device.unlock(); }

            lock_guard(const lock_guard&) = delete;
            lock_guard& operator=(const lock_guard&) = delete;

        private:
            mutex_type&  _M_device;
            bool lock;
    };

    class Mutex {
        public:
            Mutex(){
                this->mutex = std::make_shared<MutexData>();
                pthread_mutex_init(&this->mutex->mutex, nullptr);
            }

            explicit Mutex(Mutex& ref) : mutex(ref.mutex) {}
            explicit Mutex(const Mutex& ref) : mutex(ref.mutex) {}
            explicit Mutex(Mutex&& ref) : mutex(std::move(ref.mutex)) {}
            explicit Mutex(const Mutex&& ref) : mutex(ref.mutex) {}

            int lock(){
                assert(mutex);
                auto mutex = this->mutex;
                if(mutex->lockCount > 0){
                    if(mutex->threadId == pthread_self()){
                        mutex->lockCount++;
                        return 0;
                    }
                }
                auto state = pthread_mutex_lock(&mutex->mutex);
                if(state != 0) return state;

                mutex->threadId = pthread_self();
                mutex->lockCount++;
                return state;
            }

            int unlock(){
                assert(mutex);
                auto mutex = this->mutex;
                if(mutex->lockCount > 0){
                    if(mutex->threadId == pthread_self()){
                        mutex->lockCount--;
                        if(mutex->lockCount == 0) return pthread_mutex_unlock(&mutex->mutex);
                        return 0;
                    }
                }
                return pthread_mutex_unlock(&mutex->mutex);
            }

            int tryLock(){
                assert(mutex);
                auto mutex = this->mutex;
                auto state = pthread_mutex_trylock(&mutex->mutex);

                if(state == EBUSY)
                    if(mutex->threadId == pthread_self()) {
                        mutex->lockCount++;
                        return true;
                    }

                return state;
            }

            template <typename _Callable, typename... _Args>
            void execute(_Callable&& __f, _Args... __args){
                lock_guard<threads::Mutex> lock(*this);
                __f(__args...);
            }

            threads::Mutex& operator=(const threads::Mutex& other){
                mutex = other.mutex;
                return *this;
            }
            threads::Mutex& operator=(threads::Mutex&& other){
                mutex = std::move(other.mutex);
                return *this;
            }

            pthread_mutex_t native_handle(){
                return mutex->mutex;
            }
        private:
            std::shared_ptr<MutexData> mutex;
    };

    typedef lock_guard<threads::Mutex> MutexLock;
}