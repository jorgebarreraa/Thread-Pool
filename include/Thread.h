#pragma once

#define _THREAD_H

#ifndef WINDOWS
    #include <pthread.h>
    #include <cxxabi.h>
    #include <zconf.h>
#else
    #include <windows.h>

    #ifdef IGNORE
        #undef IGNORE
    #endif

    #define STRINGIZE_HELPER(x) #x
    #define STRINGIZE(x) STRINGIZE_HELPER(x)
    #define WARNING(desc) message(__FILE__ "(" STRINGIZE(__LINE__) ") : Warning: " #desc)

#ifndef __THREADS_NO_WARN_WINDOWS
    #pragma WARNING("threads::Thread is deprecated. Used std::thread!")
#endif
#endif

#include <iostream>
#include <cassert>
#include <memory>
#include <thread>
#include <mutex>
#include <functional>

#define THREAD_EXECUTE_LATER    0b00000001
#define THREAD_DETACHED         0b00000010
#define THREAD_SAVE_OPERATIONS  0b00000100

namespace threads {
#ifndef WINDOWS
    typedef pthread_t thread_id;
#else
    typedef DWORD thread_id;
#endif
    namespace ThreadState {
        enum {
            INIT,
            STARTING,
            RUNNING,
            STOPPING,
            STOPPED
        };
    }

    class Thread;
    namespace impl {
        struct ThreadBase {
                friend class threads::Thread;
            public:
#ifndef WINDOWS
                typedef void* thread_argument_t;
#else
                typedef LPVOID thread_argument_t;
#endif

                explicit ThreadBase(uint8_t opMask) : optionMask(opMask) {}
                ~ThreadBase();

                thread_id native_handle(){ return _pthread; }

                void start(const std::shared_ptr<ThreadBase> &selfPtr);

                void detach(std::shared_ptr<ThreadBase> selfLock = nullptr);

                void cancel(std::shared_ptr<ThreadBase> selfLock = nullptr);

                int state(){ return _state; }

                bool operator==(const ThreadBase& ref){
                    return ref._pthread == this->_pthread;
                }
            private:
                static void* threadInvoke(thread_argument_t);

            private:
                uint8_t optionMask = 0;
                thread_id _pthread = 0;
                std::shared_ptr<ThreadBase> selfLock;

#ifdef WINDOWS
                HANDLE threadHandle = nullptr;
#endif
                uint8_t _state = ThreadState::INIT;
                uint8_t returnState{0};
                bool detached = false;

                virtual void run() = 0;

            private:
                std::string targetName;
        };

        template<typename TypeHolder>
        struct Thread : public ThreadBase {
            public:
                Thread(uint8_t opMask, TypeHolder &&fn) : ThreadBase(opMask), function(std::forward<TypeHolder>(fn)) { }

                TypeHolder function;
            private:
                void run() override {
                    function();
                }
        };
    }

    class Thread {
        public:
            Thread() = delete;
            explicit Thread(std::nullptr_t) : routine(nullptr) {}
            Thread(const Thread& ref) : routine(ref.routine) { }
            Thread(Thread&& mov) : routine(mov.routine) { }

            ~Thread(){
                routine.reset();
            }

            template<typename Callable, typename... Args>
            explicit Thread(int optionMask, Callable&& fn, Args&&... args) : routine(nullptr) {
                routine = _M_make_routine(optionMask, std::bind(std::forward<Callable>(fn), std::forward<Args>(args)...));
                if((routine->optionMask & THREAD_EXECUTE_LATER) == 0) routine->start(routine);
            }

            template<typename Callable, typename... Args>
            explicit Thread(Callable&& fn, Args&&... args) : Thread(0x00, std::forward<Callable>(fn), std::forward<Args>(args)...) { }

            Thread cancel(){
                routine->cancel(routine);
                return *this;
            }

            Thread detach(){
                routine->detach(routine);
                return *this;
            }

            Thread execute(){
                assert(routine->optionMask & THREAD_EXECUTE_LATER);
                assert(routine->_state == ThreadState::INIT);
                routine->_state = ThreadState::STARTING;
                routine->start(routine);
                return *this;
            }

		    int join(const std::chrono::microseconds& = std::chrono::microseconds(0));
            int join(const std::chrono::time_point<std::chrono::system_clock>& timeout) {
	            auto current = std::chrono::system_clock::now();
	            if(timeout < current) return EINVAL;
                return this->join(std::chrono::duration_cast<std::chrono::microseconds>(timeout - current));
            }

            int state(){
                return routine->state();
            }

            std::string name();

            Thread name(const std::string &name);

            threads::Thread& operator=(const threads::Thread& other){
                routine = other.routine;
                return *this;
            }

            bool operator!(){
                return !routine;
            }

            operator bool(){
                return routine != nullptr;
            }

            bool operator==(thread_id thread){
#ifndef WINDOWS
                return pthread_equal(routine->native_handle(), thread) == 1;
#else
                return thread == routine->native_handle();
#endif
            }

            bool operator==(Thread t){
                return routine.get() == t.routine.get();
            }

            bool operator==(const Thread& t) const {
                return routine.get() == t.routine.get();
            }
        private:
            template<typename _Callable>
            std::shared_ptr<impl::Thread<_Callable>> _M_make_routine(int opMask, _Callable &&__f) {
                // Create and allocate full data structure, not base.
                return std::make_shared<impl::Thread<_Callable>>(opMask, std::forward<_Callable>(__f));
            }

            std::shared_ptr<impl::ThreadBase> routine;
    };

    namespace self {
        inline thread_id id() {
#ifdef WINDOWS
            return GetCurrentThreadId();
#else
            return pthread_self();
#endif
        }

        template<typename _Rep, typename _Period>
        inline void sleep_for(const std::chrono::duration<_Rep, _Period>& time){
            std::this_thread::sleep_for(time);
        }
        template<typename _Rep, typename _Period>
        inline void sleep_until(const std::chrono::time_point<_Rep, _Period>& time){
            std::this_thread::sleep_until(time);
        }

        inline void yield() noexcept {
            std::this_thread::yield();
        }

		extern void detach();
    }

    struct ThreadError {
        enum value : uint8_t {
            SPAWN_FAILED,
            HANDLE_DELETE_UNDETACHED,

            UNSET
        };
    };
    struct ThreadErrorAction {
        enum value {
            RAISE,
            IGNORE,
            EXCEPTION
        };
    };

    typedef std::function<ThreadErrorAction::value(ThreadError::value /* error */)> ThreadErrorHandler;
    extern bool set_global_error_handler(const ThreadErrorHandler& /* handler */, ThreadError::value /* type */ = ThreadError::UNSET);
    extern ThreadErrorAction::value fire_error(ThreadError::value);
}