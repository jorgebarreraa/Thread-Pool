#include <pthread.h>
#include <iostream>
#include <functional>
#include <cxxabi.h>
#include <sys/types.h>
#include <syscall.h>
#include <zconf.h>
#include <vector>
#include <algorithm>

namespace threads {
    class Mutex {
        public:
            Mutex(){}
            Mutex(Mutex& ref) : mutex(ref.mutex) {}
            Mutex(const Mutex& ref) : mutex(ref.mutex) {}
            Mutex(Mutex&& ref) : mutex(ref.mutex) {}

            int lock(){
                return pthread_mutex_lock(&mutex);
            }

            int unlock(){
                return pthread_mutex_unlock(&mutex);
            }

            int tryLock(){
                return pthread_mutex_trylock(&mutex);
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

            threads::Mutex operator=(const threads::Mutex& other){
                mutex = other.mutex;
                return *this;
            }

            pthread_mutex_t native_handle(){
                return mutex;
            }
        private:
            pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    };
}