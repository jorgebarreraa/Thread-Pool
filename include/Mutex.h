#pragma once

#ifdef WINDOWS
    #define STRINGIZE_HELPER(x) #x
    #define STRINGIZE(x) STRINGIZE_HELPER(x)
    #define WARNING(desc) message(__FILE__ "(" STRINGIZE(__LINE__) ") : Warning: " #desc)

    #pragma WARNING("Mutex isn't supported on Windows")
#else
#include <cxxabi.h>
#include <pthread.h>
#include <iostream>
#include <functional>
#include <memory>
#include <cassert>
#include <mutex>

#define BT_LOG
namespace threads {
    namespace impl {
        extern std::string bt();
    }
    struct MutexData {
        pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
        pthread_t threadId = 0;

        ~MutexData() {
            pthread_mutex_destroy(&mutex);
        }
    };

    namespace lock_helpers {
	    typedef int(*integer_invoke)(void*);
	    typedef void(*void_invoke)(void*);

	    template <typename T, typename fn, typename _this, typename std::enable_if<std::is_void<T>::value, int>::type = 0>
	    bool bool_invoke(fn f, _this self) {
		    (*(void_invoke*) (void*) &f)(self); //Do some crazy stuff here to trick the compiler. Else the compiler will throw -Wpmf-conversions
		    return true;
	    };

	    template <typename T, typename fn, typename _this, typename std::enable_if<!std::is_void<T>::value, int>::type = 0>
	    bool bool_invoke(fn f, _this self) {
		    int result = (*(integer_invoke*) (void*) &f)(self); //Do some crazy stuff here to trick the compiler. Else the compiler will throw -Wpmf-conversions
		    return result == 0;
	    };

	    template<typename _Mutex>
        struct default_lock {
            bool operator()(_Mutex&  device) const {
	            return bool_invoke<decltype(device.lock())>(&_Mutex::lock, &device);
            }
        };

	    template<typename _Mutex>
	    struct default_try_lock {
		    bool operator()(_Mutex&  device) const {
			    return device.tryLock() == 0;
		    }
	    };

        template<typename _Mutex>
        struct default_unlock {
	        bool operator()(_Mutex& device) const {
		        return bool_invoke<decltype(device.unlock())>(&_Mutex::unlock, &device);
            }
        };
    }

    class Mutex;
    template<typename _Mutex, typename _lock = threads::lock_helpers::default_lock<_Mutex>, typename _unlock = threads::lock_helpers::default_unlock<_Mutex>>
    class lock_guard
    {
        public:
            typedef _Mutex mutex_type;

            explicit lock_guard(mutex_type& __m, bool lock = true) : _M_device(__m), lock(lock) {
                this->do_lock<_Mutex>();
            }

            explicit lock_guard(mutex_type* __m, bool lock = true) : _M_device(*__m), lock(lock) {
                if(!__m) this->lock = false;
                this->do_lock<_Mutex>();
            }

            virtual ~lock_guard() {
                if(this->_M_lock) {
                    if(this->lock) _unlock()(*this->_M_lock);
                    delete this->_M_lock;
                } else if(this->lock) _unlock()(_M_device);
            }

            lock_guard(const lock_guard&) = delete;
            lock_guard(lock_guard&&) = delete;
            lock_guard& operator=(const lock_guard&) = delete;

		    bool succeed(){ return this->lock; }

		    bool operator==(bool flag){ return this->lock == flag; }
		    bool operator!=(bool flag){ return !this->operator==(flag); }
		    bool operator!(){ return !this->lock; }
        private:
            template <typename T, typename std::enable_if<std::is_same<Mutex, T>::value, int>::type = 0>
            inline void do_lock() {
                if(this->lock) { //Hold the mutex even its destroyed
                    this->_M_lock = new mutex_type(this->_M_device);
                    this->lock =_lock()(_M_device);
                }
            }
            template <typename T, typename std::enable_if<!std::is_same<Mutex, T>::value, int>::type = 0>
            inline void do_lock() {
                if(this->lock) {
                    this->lock =_lock()(_M_device);
                }
            }
            mutex_type&  _M_device;
            mutex_type* _M_lock = nullptr;
            bool lock;
    };

    template <typename _Mutex, typename _lock = threads::lock_helpers::default_lock<_Mutex>, typename _unlock = threads::lock_helpers::default_unlock<_Mutex>>
    using negated_lock_guard = lock_guard<_Mutex, _unlock, _lock>;

	template <typename _Mutex, typename _lock = threads::lock_helpers::default_try_lock<_Mutex>, typename _unlock = threads::lock_helpers::default_unlock<_Mutex>>
	using try_lock_guard = lock_guard<_Mutex, _lock, _unlock>;

    class Mutex {
        public:
            Mutex(){
                this->mutex = std::make_shared<MutexData>();

                pthread_mutexattr_t attr{};
                pthread_mutexattr_init(&attr);
                pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
                pthread_mutexattr_setrobust(&attr, PTHREAD_MUTEX_ROBUST);
                pthread_mutex_init(&this->mutex->mutex, &attr);
            }

            Mutex(Mutex& ref) : mutex(ref.mutex) {}
            Mutex(const Mutex& ref) : mutex(ref.mutex) {}
            Mutex(Mutex&& ref) : mutex(std::move(ref.mutex)) {}
            Mutex(const Mutex&& ref) : mutex(ref.mutex) {}

            int lock(){
                assert(mutex);
                auto mutex = this->mutex;
                auto state = pthread_mutex_lock(&mutex->mutex);
                if(state == EOWNERDEAD) {
                    pthread_mutex_consistent(&mutex->mutex);
                    std::cerr << "Mutex owner dies without unlocking!" << std::endl;
                } else if(state == ENOTRECOVERABLE) {
                    pthread_mutex_consistent(&mutex->mutex);
                    std::cerr << "[Mutex] Fatal: Mutex owner dies without unlocking and mutex isn't recoverable anymore!" << std::endl;
                    return ENOTRECOVERABLE;
                }
                if(state == 0) retainLock();
                return state;
            }

            int unlock(){
                assert(mutex);
                return pthread_mutex_unlock(&this->mutex->mutex);
            }

            int tryLock(){
                assert(mutex);
                auto mutex = this->mutex;
                auto state = pthread_mutex_trylock(&mutex->mutex);

                if(state == EOWNERDEAD) {
                    pthread_mutex_consistent(&mutex->mutex);
                    std::cerr << "Mutex owner dies without unlocking!" << std::endl;
                } else if(state == ENOTRECOVERABLE) {
                    pthread_mutex_consistent(&mutex->mutex);
                    std::cerr << "[Mutex] Fatal: Mutex owner dies without unlocking and mutex isn't recoverable anymore!" << std::endl;
                    return ENOTRECOVERABLE;
                } else if(state == 0) retainLock();

                return state;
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
		    inline void retainLock() {
			    mutex->threadId = pthread_self();
		    }

            std::shared_ptr<MutexData> mutex;
    };

    typedef lock_guard<threads::Mutex> MutexLock;
	typedef try_lock_guard<threads::Mutex> MutexTryLock;
    typedef negated_lock_guard<threads::Mutex> NegatedMutexLock;
}

#endif