#pragma once

#ifndef _WIN32
    #include <pthread.h>
#else
    #include <windows.h>
#endif
#include <cxxabi.h>
#include <memory>
#include <cassert>
#include <mutex>
#include <iostream>
#include <zconf.h>

#define THREAD_EXECUTE_LATER    0b00000001
#define THREAD_DETACHED         0b00000010
#define THREAD_SAVE_OPERATIONS  0b00000100


namespace threads {
#ifndef _WIN32
    typedef pthread_t thread_id;
#else
    typedef DWORD thread_id;
#endif
    namespace ThreadState {
        enum {
            STARTING,
            RUNNING,
            STOPPING,
            STOPPED
        };
    }

    class Thread;
    struct ThreadImplBase {
            friend class Thread;
        public:
            ThreadImplBase(uint8_t opMask) : optionMask(opMask) {}
            ~ThreadImplBase(){ }

            thread_id native_handle(){ return _pthread; }

            void start(const std::shared_ptr<ThreadImplBase> &selfPtr);

            void detach(std::shared_ptr<ThreadImplBase> selfLock = nullptr);

            void cancel(std::shared_ptr<ThreadImplBase> selfLock = nullptr);

            int state(){
                return _state;
            }

            bool operator==(const ThreadImplBase& ref){
                return ref._pthread == this->_pthread;
            }
        private:
#ifndef _WIN32
            static void* threadInvoke(void* ptr){
#else
            static DWORD threadInvoke(LPVOID ptr){
#endif
                auto base = (ThreadImplBase*) ptr;
                try {
                    base->_state = ThreadState::RUNNING;
                    base->run();
                    base->_state = ThreadState::STOPPED;
                    base->returnState = 0;
                    base->selfLock = nullptr;
                }catch(const __cxxabiv1::__forced_unwind&){
                    base->_state = ThreadState::STOPPED;
                    base->returnState = 1;
                    base->selfLock = nullptr;
                    throw;
                } catch(...){
                    base->_state = ThreadState::STOPPED;
                    base->returnState = 2;
                    base->selfLock = nullptr;
                    throw;
                }

#ifndef _WIN32
                return nullptr;
#else
                return 0;
#endif
            }

        private:
            uint8_t optionMask;
            std::shared_ptr<ThreadImplBase> selfLock;

            thread_id _pthread = 0;
#ifdef _WIN32
            HANDLE threadHandle = nullptr;
#endif
            uint8_t _state = ThreadState::STARTING;
            uint8_t returnState;
            bool detached = false;

            virtual void run() = 0;
    };

    template<typename TypeHolder>
    struct ThreadImpl : public ThreadImplBase {
        public:
            ThreadImpl(uint8_t opMask, TypeHolder &&fn) : ThreadImplBase(opMask), function(std::forward<TypeHolder>(fn)) { }

            TypeHolder function;
        private:
            void run() override {
                function();
            }
    };

    class Thread {
        public:
            //static Thread current();

            Thread() = delete;

            Thread(nullptr_t) : routine(nullptr) {}

            Thread(Thread& ref) : routine(ref.routine), implPtr(ref.routine.get()) { }

            Thread(const Thread& ref) : routine(ref.routine) { }

            Thread(Thread&& mov) : routine(mov.routine) { }

            template<typename Callable, typename... Args>
            explicit Thread(int optionMask, Callable&& fn, Args&&... args) : routine(nullptr) {
                routine = _M_make_routine(optionMask, std::__bind_simple(std::forward<Callable>(fn), std::forward<Args>(args)...));
                implPtr = routine.get();
                if(!(routine->optionMask & THREAD_EXECUTE_LATER)) routine->start(routine);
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
                assert(routine->_state == ThreadState::STARTING);

                routine->start(routine);
                return *this;
            }

            int join(const std::chrono::time_point<std::chrono::system_clock>& = std::chrono::time_point<std::chrono::system_clock>());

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
#ifndef _WIN32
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
            std::shared_ptr<ThreadImpl<_Callable>> _M_make_routine(int opMask, _Callable &&__f) {
                // Create and allocate full data structure, not base.
                return std::make_shared<ThreadImpl<_Callable>>(opMask, std::forward<_Callable>(__f));
            }

            std::shared_ptr<ThreadImplBase> routine;
            ThreadImplBase* implPtr = nullptr;
    };
}