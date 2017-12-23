#pragma once

#include <pthread.h>
#include <iostream>
#include <functional>
#include <memory>
#include <cxxabi.h>

namespace threads {
    struct MutexData {
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        pthread_t threadId = 0;
        size_t lockCount = 0;
    };

    class Mutex {
        public:
            Mutex(){
                this->mutex = std::make_shared<MutexData>();
                pthread_mutex_init(&this->mutex->mutex, nullptr);
            }

            Mutex(Mutex& ref) : mutex(ref.mutex) {}
            Mutex(const Mutex& ref) : mutex(ref.mutex) {}
            Mutex(Mutex&& ref) : mutex(ref.mutex) {}

            int lock(){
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
                if(mutex->lockCount > 0){
                    if(mutex->threadId == pthread_self()){
                        mutex->lockCount--;
                        if(mutex->lockCount == 0) return pthread_mutex_unlock(&mutex->mutex);
                    }
                }
                return pthread_mutex_unlock(&mutex->mutex);
            }

            int tryLock(){
                auto state = pthread_mutex_trylock(&mutex->mutex);

                if(state == EBUSY)
                    if(mutex->threadId == pthread_self()) return true;

                return state;
            }

            template <typename _Callable, typename... _Args>
            void execute(_Callable&& __f, _Args... __args){
                lock();
                try {
                    __f(__args...);
                } catch(const __cxxabiv1::__forced_unwind&){
                    unlock();
                    throw;
                } catch (...){
                    unlock();
                    throw;
                }
                unlock();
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
}