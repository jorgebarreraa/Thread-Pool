#include <thread>
#include <cstring>
#include <fstream>
#include <map>
#include "../include/Thread.h"

using namespace std;
using namespace std::chrono;
using namespace threads;

const auto prefix = "[Thread] ";
std::map<ThreadError::value, ThreadErrorHandler> _threads_global_error_handlers;

bool threads::set_global_error_handler(const ThreadErrorHandler& handler, ThreadError::value type) {
    _threads_global_error_handlers[type] = handler;
    return true;
}

ThreadErrorAction::value threads::fire_error(threads::ThreadError::value type) {
    if(_threads_global_error_handlers[type])
        return _threads_global_error_handlers[type](type);
    else if(type != ThreadError::UNSET && _threads_global_error_handlers[ThreadError::UNSET])
        return _threads_global_error_handlers[ThreadError::UNSET](type);
    return ThreadErrorAction::RAISE;
}

int Thread::join(const microseconds& timeout) {
    while(routine->_state < ThreadState::RUNNING)
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); //Should just take a little moment
    if(!(routine->optionMask & THREAD_SAVE_OPERATIONS)) assert(routine->_state == ThreadState::RUNNING);
    else if((routine->optionMask & THREAD_DETACHED) > 0) {
		if(routine->_state == ThreadState::STOPPED) return 0; //Join succeed (Thread already done :D)
	    return -1; /* thread has been detached! */
    }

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
        auto result = pthread_timedjoin_np(routine->native_handle(), nullptr, &ts);
        if(result == 0) {
        	routine->optionMask |= THREAD_DETACHED; /* we've joined it */
        }
        return result;
    } else {
		auto result = pthread_join(routine->native_handle(), nullptr);;
	    if(result == 0) {
		    routine->optionMask |= THREAD_DETACHED; /* we've joined it */
	    }
	    return result;
    }
#else
    if(timeout.count() > 0) {
        auto state = WaitForSingleObject(routine->threadHandle, duration_cast<milliseconds>(timeout).count());
        //TODO test result state?
        auto begin = system_clock::now();
        while(system_clock::now() - begin < timeout){
            if(routine->_state > ThreadState::RUNNING)
                return 0;
            this_thread::yield();
            /* Uhh that could be better! */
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

#ifndef WINDOWS
#include <sys/sysinfo.h>
unique_ptr<struct sysinfo, decltype(::free)*> system_memory_info() {
    unique_ptr<struct sysinfo, decltype(::free)*> result(new struct sysinfo, ::free);

    auto state = sysinfo(result.get());
    if(state != 0) {
        cerr << "[Thread] sysinfo(...) returned " << state << endl;
        cerr << "[Thread] Error: " << errno << " => " << strerror(errno) << endl;
        result.reset();
    }

    return result;
}

inline void process_info(size_t& invoked_threads, size_t& resident_set) {
    invoked_threads = 0UL;
    resident_set = 0UL;

    size_t vsize;
    long rss;
    {
        std::string ignore;
        std::string _vm_usage;
        std::ifstream ifs("/proc/self/stat", std::ios_base::in);
        ifs >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore
            >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> ignore >> invoked_threads
            >> ignore >> ignore >> ignore >> (unsigned long&) rss;
        cerr << _vm_usage << endl;
    }

    long page_size_kb = sysconf(_SC_PAGE_SIZE) / 1024; // in case x86-64 is configured to use 2MB pages
    resident_set = rss * (size_t) page_size_kb * 1024UL;
}
#endif

#define STOPPED(this, state) \
this->_state = ThreadState::STOPPED; \
this->returnState = (state);\
this->selfLock = nullptr;\

void impl::ThreadBase::start(const std::shared_ptr<impl::ThreadBase> &selfPtr) {
    selfLock = selfPtr;
    assert(selfLock.get() == this);

#ifndef WINDOWS
    auto state = pthread_create(&_pthread, nullptr, impl::ThreadBase::threadInvoke, this);
    if(state != 0 || !_pthread) {
        if(errno == ENOMEM) {
            size_t reserved_memory, invoked_threads, thread_size;
            process_info(invoked_threads, reserved_memory);

            auto system_info = system_memory_info();
            {
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_getstacksize(&attr, &thread_size);
            }
            cerr << prefix << "Could not spawn new thread! Run out of memory?" << endl;
            cerr << prefix << "Running Threads  : " << invoked_threads << endl;
            cerr << prefix << "Thread stack size: " << thread_size << " bytes" << endl;
            cerr << prefix << "Memory info:" << endl;
            if(!system_info) {
                cerr << prefix << "  -- could not get system info --" << endl;
            } else {
                cerr << prefix << "  Total memory               : " << system_info->totalram << " bytes" << endl;
                cerr << prefix << "  Available memory           : " << system_info->freeram << " bytes" << endl;
                cerr << prefix << "  Used memory                : " << (system_info->totalram - system_info->freeram) << " bytes" << endl;
            }
            cerr << prefix << "  Reserved memory by process : " << reserved_memory << " bytes ";
            if(reserved_memory > 0 && system_info)
                cerr << "(" << ((double) reserved_memory / system_info->totalram) * 100.0 << "%)" << endl;
            else
                cerr << "(???%)" << endl;

            cerr << prefix << endl << prefix << "Retrying to allocate thread 3x" << endl;
            for(int i = 0; i < 3; i++) {
                state = pthread_create(&_pthread, nullptr, impl::ThreadBase::threadInvoke, this);
                if(state == 0 && _pthread) break;
            }
            if(state == 0 && _pthread)
                goto succeeded;

            cerr << prefix << "Failed to create thread even after tree attempts" << endl;
        } else if(errno == EAGAIN) {
            size_t reserved_memory, invoked_threads;
            process_info(invoked_threads, reserved_memory);

            cerr << prefix << "Failed to spawn new thread!" << endl;
            cerr << prefix << "Max number of thread exceeded!" << endl;
            cerr << prefix << "Current thread count: " << invoked_threads << endl;
        } else {
            cerr << prefix << "Could not spawn new thread. This is fatal! (" << (_pthread ? "Invalid result state" : "Invalid pointer") << ")" << endl;
            cerr << prefix << "Return code  : " << state << endl;
            cerr << prefix << "Errno        : " << errno << endl;
            cerr << prefix << "Errno message: " << strerror(errno) << endl;
        }

        auto action = threads::fire_error(ThreadError::SPAWN_FAILED);
        if(action == ThreadErrorAction::IGNORE) {
            STOPPED(this, 5);
            return;
        } else if(action == ThreadErrorAction::EXCEPTION) {
            __throw_ios_failure("failed to spawn new thread!");
        } else {
            cerr << prefix << "Stopping process!" << endl;
            std::exit(1);
        }
    }

    succeeded:
    if(!this->targetName.empty()) {
        pthread_setname_np(_pthread, this->targetName.c_str());
        this->targetName.clear();
    }
#else
    threadHandle = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(threadInvoke), this, 0, &_pthread);
    if(!threadHandle) {
        cerr << "coult not create new thread" << endl;
    }
    cout << threadHandle << endl;
#endif

    if((optionMask & THREAD_DETACHED) > 0) this->detach(selfPtr);
}

impl::ThreadBase::~ThreadBase() {
    if(this->_pthread && (this->optionMask & THREAD_DETACHED) == 0) {
#ifndef WIN32
        if(pthread_detach(this->_pthread) == EINVAL) /* shall be EINVAL else it hasnt be detached! */
            return;
#endif
        cerr << prefix << "Deleting thread handle with a still running and not detached thread in it!" << endl;
        auto action = threads::fire_error(ThreadError::HANDLE_DELETE_UNDETACHED);
        if(action == ThreadErrorAction::IGNORE) {
            return;
        } else if(action == ThreadErrorAction::EXCEPTION) {
            throw std::logic_error("thread handle got deleted, but thread isn't detached!");
        } else {
            cerr << prefix << "Stopping process!" << endl;
            std::exit(1);
        }
    }
}

void impl::ThreadBase::detach(std::shared_ptr<impl::ThreadBase> selfLock){
    if (!this->selfLock) return;
    if(!selfLock) selfLock = this->selfLock;
    assert(selfLock.get() == this);
    assert(!this->detached);
    this->detached = true;

#ifndef WINDOWS
	this->optionMask |= THREAD_DETACHED;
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


    impl::ThreadBase::thread_argument_t impl::ThreadBase::threadInvoke(thread_argument_t argument){
        auto base = (impl::ThreadBase*) argument;
        try {
            base->_state = ThreadState::RUNNING;
            base->run();
            base->_state = ThreadState::STOPPED;
            base->returnState = 0;
            base->selfLock = nullptr;
        }
#ifndef WINDOWS
        catch(const __cxxabiv1::__forced_unwind&){
            STOPPED(base, 1);
            throw;
        }
#endif
        catch(const std::exception& ex){
            cerr << "std::exception reached thread root. what() -> " << ex.what() << endl;
            STOPPED(base, 3);
            std::rethrow_exception(std::current_exception());
        } catch(const char* ex){
            cerr << "const char* reached thread root. what -> " << ex << endl;
            STOPPED(base, 4);
            std::rethrow_exception(std::current_exception());
        }catch(...){
            cerr << "An unknown exception reached thread root." << endl;
            STOPPED(base, 2);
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
    cerr << "Could not detach a thread on windows!" << endl;
    //#error "Not implemented for windows"
#else
    pthread_detach(pthread_self());
#endif
}