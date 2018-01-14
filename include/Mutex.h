#pragma once

#include <pthread.h>
#include <iostream>
#include <functional>
#include <memory>
#include <cxxabi.h>
#include <cassert>

namespace threads {
    struct MutexData {
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        pthread_t threadId = 0;
        size_t lockCount = 0;
    };

    /// Assume the calling thread has already obtained mutex ownership
    /// and manage it.
    struct adopt_lock_t { };

    /// Tag used to make a scoped lock take ownership of a locked mutex.
    constexpr adopt_lock_t	adopt_lock { };

    template<typename _Mutex>
    class lock_guard
    {
        public:
            typedef _Mutex mutex_type;

            explicit lock_guard(mutex_type& __m) : _M_device(__m)
            { _M_device.lock(); }

            lock_guard(mutex_type& __m, adopt_lock_t) : _M_device(__m)
            { } // calling thread owns mutex

            ~lock_guard()
            { _M_device.unlock(); }

            lock_guard(const lock_guard&) = delete;
            lock_guard& operator=(const lock_guard&) = delete;

        private:
            mutex_type&  _M_device;
    };

    class Mutex {
        public:
            Mutex(){
                this->mutex = std::make_shared<MutexData>();
                pthread_mutex_init(&this->mutex->mutex, nullptr);
            }

            explicit Mutex(Mutex& ref) : mutex(ref.mutex) {}
            explicit Mutex(const Mutex& ref) : mutex(ref.mutex) {}
            explicit Mutex(Mutex&& ref) : mutex(ref.mutex) {}

            int lock(){
                assert(mutex);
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
                if(mutex->lockCount > 0){
                    if(mutex->threadId == pthread_self()){
                        mutex->lockCount--;
                        if(mutex->lockCount == 0) return pthread_mutex_unlock(&mutex->mutex);
                    }
                }
                return pthread_mutex_unlock(&mutex->mutex);
            }

            int tryLock(){
                assert(mutex);
                auto state = pthread_mutex_trylock(&mutex->mutex);

                if(state == EBUSY)
                    if(mutex->threadId == pthread_self()) return true;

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

            pthread_mutex_t native_handle(){
                return mutex->mutex;
            }
        private:
            std::shared_ptr<MutexData> mutex;
    };

    typedef lock_guard<threads::Mutex> MutexLock;
}