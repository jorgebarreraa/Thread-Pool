//
// Created by WolverinDEV on 23.12.2017.
//

#include "../include/Thread.h"

using namespace std;
using namespace std::chrono;

namespace threads {
    int Thread::join(const std::chrono::time_point<std::chrono::system_clock>& timeout) {
        while(routine->_state < ThreadState::RUNNING) std::this_thread::sleep_for(std::chrono::milliseconds(1)); //Sould just take a little moment
        if(!(routine->optionMask & THREAD_SAVE_OPERATIONS)) assert(routine->_state == ThreadState::RUNNING);
        else if(routine->_state != ThreadState::RUNNING) return -2;

#ifndef _WIN32

        if(timeout.time_since_epoch().count() > 0) {
            return pthread_timedjoin_np(routine->pthread(), nullptr, timeout);
        else
            return pthread_join(routine->native_handle(), nullptr);
#else
        if(timeout.time_since_epoch().count() > 0) {
            if(timeout <= system_clock::now()) return 0;
            auto state = WaitForSingleObject(routine->threadHandle, duration_cast<milliseconds>(timeout - system_clock::now()).count());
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
#ifndef _WIN32
        pthread_setname_np(routine->pthread(), name.c_str());
#endif
        return *this;
    }

    std::string Thread::name(){
#ifndef _WIN32
        char buffer[512];
        pthread_getname_np(routine->native_handle(), &buffer[0], 512);
        return std::string(buffer);
#endif
        return "";
    }


    void ThreadImplBase::start(const std::shared_ptr<ThreadImplBase> &selfPtr) {
        assert(selfPtr.get() == this);
        selfLock = selfPtr;

#ifndef _WIN32
        pthread_create(&_pthread, nullptr, threadInvoke, this);
#else
        threadHandle = CreateThread(nullptr, 0, threadInvoke, this, 0, &_pthread);
        if(!threadHandle) {
            cerr << "coult not create new thread" << endl;
        }
        cout << threadHandle << endl;
#endif

        if(optionMask & THREAD_DETACHED) detach(selfPtr);
    }

    void ThreadImplBase::detach(std::shared_ptr<ThreadImplBase> selfLock){
        if(!selfLock) selfLock = this->selfLock;
        assert(selfLock.get() == this);
        assert(!detached);
        detached = true;

#ifndef _WIN32
        pthread_detach(_pthread);
#endif
    }

    void ThreadImplBase::cancel(std::shared_ptr<ThreadImplBase> selfLock) {
        if(!selfLock) selfLock = this->selfLock;
        assert(selfLock.get() == this);
        if(state() != ThreadState::RUNNING) return;
#ifndef _WIN32
        pthread_cancel(_pthread);
#else
        TerminateThread(threadHandle, 0);
#endif
    }
}