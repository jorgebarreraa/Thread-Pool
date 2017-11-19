#pragma once

#include <stddef.h>
#include <memory>
#include <stdexcept>
#include <sstream>
#include <time.h>
#include <unistd.h>
#include <iostream>

//#define FUTURE_USE_PTHREAD
#ifdef FUTURE_USE_PTHREAD
    #include <pthread.h>
#else
    #include <thread>
#endif

#define FUTURE_TIMEOUT_

namespace WolverinDEV {
    inline timespec operator-(timespec& a, timespec& b){
        timespec out;
        if(a.tv_nsec < b.tv_nsec){
            a.tv_nsec = a.tv_nsec + (uint64_t) 1000 * (uint64_t) 1000 * (uint64_t) 1000;
            a.tv_sec = a.tv_sec - 1;
        }
        out.tv_sec = a.tv_sec - b.tv_sec;
        out.tv_nsec = a.tv_nsec - b.tv_nsec;
        return out;
    }

    inline bool operator>(const timespec& a,const timespec& b){
        if(a.tv_sec > b.tv_sec) return true;
        if(a.tv_sec == b.tv_sec && a.tv_nsec > b.tv_nsec) return true;
        return false;
    }

    inline bool operator<(const timespec& a,const timespec& b){
        return operator>(b, a);
    }

    namespace FutureState {
        enum {
            SUCCESS,
            FAILED,
            WORKING
        };

        static inline bool isResponseAvariable(int state){
            return state == SUCCESS || state == FAILED;
        }
    }

    template <typename Type>
    struct DefaultAllocator {
        Type* operator()(const Type& ref){
            return new Type(ref);
        }
    };

    class InvalidFutureException;

    template <typename T>
    struct FutureHandleData {
        public:
            std::unique_ptr<T> object = nullptr;
            int state = FutureState::WORKING;

            FutureHandleData(){ }

            ~FutureHandleData(){ }
    };

    template <typename T, typename Deleter = std::default_delete<T>, typename Allocator = DefaultAllocator<T>>
    class Future {
        public:
            static Future<T, Deleter, Allocator> fail(){
                Future<T, Deleter, Allocator> instance;
                instance.failed();
                return instance;
            }

            Future() noexcept : _data(new FutureHandleData<T>()) { }

            Future(T object) noexcept : Future(Allocator()(object)){
            }

            Future(T* object) noexcept : Future() {
                this->done(object);
            }

            Future(const Future& ref) : _data(ref._data) { }

            Future(Future* ref) : _data(ref->_data) { }

            ~Future() { }

            void done(T obj, Allocator allocator = Allocator()){
                this->done(allocator(obj));
            }

            void done(T* ptr, Deleter deleter = Deleter()){
                if(FutureState::isResponseAvariable(_data->state)){
                    if(ptr) deleter(ptr);
                    throw InvalidFutureException("Alredy have a result!");
                }
                _data->object = std::unique_ptr<T>(ptr, deleter);
                _data->state = FutureState::SUCCESS;
            }

            void done(nullptr_t){
                if(FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Alredy have a result!");
                _data->state = FutureState::SUCCESS;
            }
            void failed(){
                if(FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Alredy have a result!");
                _data->state = FutureState::FAILED;
            }


            int getState(){
                return _data->state;
            }

            bool isSuccess(){
                return _data->state == FutureState::SUCCESS;
            }

            bool isFailed(){
                return _data->state == FutureState::FAILED;
            }

            bool isNull(){
                return get() == nullptr;
            }


            bool wait(timespec timeout, uint32_t speed = 10){
                return wait(&timeout, speed);
            }

            /**
             * @param timeout The wait timeout (when null then unlimited)
             * @param speed  The speed for recheck status
             * @return
             */
            bool wait(timespec* timeout = nullptr, uint32_t speed = 10){
                timespec start, current;
                if(timeout){
                    timespec_get(&start, TIME_UTC);
                    timespec_get(&current, TIME_UTC);
                }

                if(_data->state != FutureState::WORKING)
                    return true;
                do {
                    usleep(speed);
                    if(_data->state != FutureState::WORKING)
                        return true;
                    if(timeout) timespec_get(&current, TIME_UTC);
                } while (timeout == nullptr || current - start < *timeout);
                return false;
            }

            T* get(){
                if(!FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Still working (State: "+std::to_string(_data->state)+")");
                if(_data->state == FutureState::FAILED) throw InvalidFutureException("Future failed! Cant get the result!");
                return _data->object.get();
            }

            T& getR(){
                return *get();
            }

            T& getROr(T elm){
                auto e = get();
                if(e) return *e;
                return elm;
            }

            T* waitAndGet(timespec* timeout = nullptr, uint32_t speed = 10){
                if(this->wait(timeout, speed)) return this->get();
                return nullptr;
            }

            void getSync(std::function<void(T*)> fn, timespec* timeout = nullptr, uint32_t speed = 10){
                Future<T> copy = this; //Copy this to ceep the data when maybe the lvalue get deleted
                if(copy.wait(timeout, speed))
                    fn(copy.get());
                else
                    fn(nullptr);
            }

            void getSyncR(std::function<void(T)> fn, T _default, timespec* timeout = nullptr, uint32_t speed = 10){
                return getSync([fn, _default](T* obj){
                    if(obj) fn(*obj);
                    else fn(_default);
                });
            }

            void getSyncR(std::function<void(T&)> fn, T& _default, timespec* timeout = nullptr, uint32_t speed = 10){
                return getSync([fn, _default](T* obj){
                    if(obj) fn(*obj);
                    else fn(_default);
                });
            }

            void get(std::function<void(T*)> fn, timespec* timeout = nullptr, uint32_t speed = 10){
#ifdef  FUTURE_USE_PTHREAD
                #error Not implemented yet!
#else
                Future<T> copy = this; //Copy this to ceep the data when maybe the lvalue get deleted
                std::thread([copy, fn, timeout, speed](){
                    if(copy.wait(timeout, speed))
                        fn(copy.get());
                    else
                        fn(nullptr);
                }).detach();
#endif
            }

            void getR(std::function<void(T&)> fn, T& _default, timespec* timeout = nullptr, uint32_t speed = 10){
                get([fn, _default](T* obj){
                    if(obj) fn(*obj);
                    else fn(_default);
                });
            }

            void getR(std::function<void(T)> fn, T _default, timespec* timeout = nullptr, uint32_t speed = 10){
                get([fn, _default](T* obj){
                    if(obj) fn(*obj);
                    else fn(_default);
                });
            }

            operator T*(){
                return get();
            }

            operator T&(){
                return getR();
            }
        private:
            std::shared_ptr<FutureHandleData<T>>_data = nullptr;
    };

    class InvalidFutureException : public std::runtime_error {
        public:
            InvalidFutureException(std::string message) : InvalidFutureException(message.c_str()){}
            InvalidFutureException(const char* message) : runtime_error("unexpected state"), message(message){}

            virtual const char* what() const throw() {
                std::stringstream ss;
                ss << "Invalid future state! (";
                ss << message << ")";
                return ss.str().c_str();
            }

        private:
            const char* message;
    };
}