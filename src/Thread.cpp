//
// Created by WolverinDEV on 23.12.2017.
//

#include <thread>
#include <cstring>
#include "../include/Thread.h"

using namespace std;
using namespace std::chrono;

namespace threads {
    int Thread::join(const microseconds& timeout) {
        while(routine->_state < ThreadState::RUNNING) std::this_thread::sleep_for(std::chrono::milliseconds(1)); //Should just take a little moment
        if(!(routine->optionMask & THREAD_SAVE_OPERATIONS)) assert(routine->_state == ThreadState::RUNNING);
        else if(routine->_state != ThreadState::RUNNING) return 0; //Join succeed (Thread already done :D)

#ifndef WINDOWS
        if(timeout.count() > 0) {
	        timespec ts{};
	        if (clock_gettime(CLOCK_REALTIME, &ts) == -1) { return -3; }

	        ts.tv_sec += duration_cast<seconds>(timeout).count();
            int64_t nanos = ts.tv_nsec;
            nanos += timeout.count() % 1000000;
	        if(nanos > 1000000)
                ts.tv_sec += 1;
            ts.tv_nsec = nanos % 1000000;
            return pthread_timedjoin_np(routine->native_handle(), nullptr, &ts);
        } else
            return pthread_join(routine->native_handle(), nullptr);
#else
        if(timeout.time_since_epoch().count() > 0) {
            if(timeout <= system_clock::now()) return -1;
            auto state = WaitForSingleObject(routine->threadHandle, duration_cast<milliseconds>(timeout).count());
            //TODO test result state?
            while(system_clock::now() < timeout){
                if(routine->_state > ThreadState::RUNNING) return 0;
            }
            return state;
        } else {
            return WaitForSingleObject(routine->threadHandle, INFINITE);
        }
#endif
        return -3;
    }

    Thread Thread::name(const std::string &name) {
        if(routine->state() == ThreadState::INIT){
            routine->targetName = name;
            return *this;
        }

#ifndef WINDOWS
        pthread_setname_np(routine->native_handle(), name.c_str());
#endif
        return *this;
    }

    std::string Thread::name(){
        if(routine->state() == ThreadState::INIT)
            return routine->targetName;
#ifndef WINDOWS
        char buffer[512];
        pthread_getname_np(routine->native_handle(), &buffer[0], 512);
        return std::string(buffer);
#endif
        return "";
    }


    void impl::ThreadBase::start(const std::shared_ptr<impl::ThreadBase> &selfPtr) {
        selfLock = selfPtr;
        assert(selfLock.get() == this);

#ifndef WINDOWS
        auto state = pthread_create(&_pthread, nullptr, impl::ThreadBase::threadInvoke, this);
	    if(state != 0 || !_pthread) {
		    cerr << "[Thread] Could not spawn new thread. This is fatal! (" << (_pthread ? "Invalid result state" : "Invalid pointer") << ")" << endl;
		    cerr << "[Thread] Return code  : " << state << endl;
		    cerr << "[Thread] Errno        : " << errno << endl;
		    cerr << "[Thread] Errno message: " << strerror(errno) << endl;
	        std::exit(1);
	    }
        if(!this->targetName.empty()) {
            pthread_setname_np(_pthread, this->targetName.c_str());
            this->targetName.clear();
        }
#else
        threadHandle = CreateThread(nullptr, 0, threadInvoke, this, 0, &_pthread);
        if(!threadHandle) {
            cerr << "coult not create new thread" << endl;
        }
        cout << threadHandle << endl;
#endif

        if((optionMask & THREAD_DETACHED) > 0) this->detach(selfPtr);
    }

    void impl::ThreadBase::detach(std::shared_ptr<impl::ThreadBase> selfLock){
        if (!this->selfLock) return;
        if(!selfLock) selfLock = this->selfLock;
        assert(selfLock.get() == this);
        assert(!this->detached);
        this->detached = true;

#ifndef WINDOWS
        pthread_detach(this->_pthread);
#endif
    }

    void impl::ThreadBase::cancel(std::shared_ptr<impl::ThreadBase> selfLock) {
        if (!this->selfLock) return;
        if (!selfLock) selfLock = this->selfLock;
        assert(selfLock.get() == this);
        if (this->state() != ThreadState::RUNNING) return;
#ifndef WINDOWS
        pthread_cancel(this->_pthread);
#else
        TerminateThread(threadHandle, 0);
#endif
    }


#define STOPPED(state) \
    base->_state = ThreadState::STOPPED; \
    base->returnState = (state);\
    base->selfLock = nullptr;\

#ifndef WINDOWS
        void* impl::ThreadBase::threadInvoke(void* ptr){
#else

        DWORD impl::ThreadBase::threadInvoke(LPVOID ptr){
#endif
            auto base = (impl::ThreadBase*) ptr;
            try {
                base->_state = ThreadState::RUNNING;
                base->run();
                base->_state = ThreadState::STOPPED;
                base->returnState = 0;
                base->selfLock = nullptr;
            }
#ifndef WINDOWS
            catch(const __cxxabiv1::__forced_unwind&){
                STOPPED(1);
                throw;
            }
#endif
            catch(const std::exception& ex){
                cerr << "std::exception reached thread root. what() -> " << ex.what() << endl;
                STOPPED(3);
                std::rethrow_exception(std::current_exception());
            } catch(const char* ex){
                cerr << "const char* reached thread root. what -> " << ex << endl;
                STOPPED(4);
                std::rethrow_exception(std::current_exception());
            }catch(...){
                cerr << "An unknown exception reached thread root." << endl;
                STOPPED(2);
                std::rethrow_exception(std::current_exception());
            }

#ifndef WINDOWS
            return nullptr;
#else
            return 0;
#endif
        }

	void self::detach() {
#ifdef WINDOWS
		#error "Not implemented for windows"
#else
		pthread_detach(pthread_self());
#endif
	}
}