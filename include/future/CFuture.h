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
#include <cstring>

#endif

#define FUTURE_TIMEOUT_
#define EASY_DEBUG_SHARED_PTR

namespace future {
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
        Type* operator()(Type&& ref){
            return new Type(std::forward<Type&&>(ref));
        }
    };

    class InvalidFutureException;

    template <typename T>
    struct FutureHandleData {
        public:
            std::unique_ptr<T> object = nullptr;
            int state = FutureState::WORKING;

            FutureHandleData(){}

            ~FutureHandleData(){}
    };

    template <typename T, typename Deleter = std::default_delete<T>, typename Allocator = DefaultAllocator<T>>
    class Future {
        public:
            Future(Future<T, Deleter, Allocator>& ref) : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future(const Future<T, Deleter, Allocator>& ref) : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }
            Future(Future<T, Deleter, Allocator>&& ref) : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future() noexcept : _data(new FutureHandleData<T>()) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future(T object) noexcept : Future(Allocator()(object)){
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future(T* object) noexcept : Future() {
                this->done(object);
            }

            ~Future() { }

            Future<T, Deleter, Allocator> operator=(Future<T, Deleter, Allocator>& ref){
                _data = ref._data;
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
                return *this;
            };

            void done(T obj, Allocator allocator = Allocator()) const {
                this->done(allocator(std::forward<T&&>(obj)));
            }

            void done(T* ptr, Deleter deleter = Deleter()) const {
                if(FutureState::isResponseAvariable(_data->state)){
                    if(ptr) deleter(ptr);
                    throw InvalidFutureException("Already have a result!");
                }
                _data->object = std::unique_ptr<T>(ptr, deleter);
                _data->state = FutureState::SUCCESS;
            }

            void done(nullptr_t) const {
                if(FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Already have a result!");
                _data->state = FutureState::SUCCESS;
            }

            void failed() const {
                if(FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Already have a result!");
                _data->state = FutureState::FAILED;
            }


            int getState() const {
                return _data->state;
            }

            bool isSuccess() const {
                return _data->state == FutureState::SUCCESS;
            }

            bool isFailed() const {
                return _data->state == FutureState::FAILED;
            }

            bool isNull() const {
                return get() == nullptr;
            }


            bool wait(timespec timeout, uint32_t speed = 10) const {
                return wait(&timeout, speed);
            }

            /**
             * @param timeout The wait timeout (when null then unlimited)
             * @param speed  The speed for recheck status
             * @return
             */
            bool wait(timespec* timeout = nullptr, uint32_t speed = 10) const {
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

            T* get() const {
                if(!FutureState::isResponseAvariable(_data->state)) throw InvalidFutureException("Still working (State: "+std::to_string(_data->state)+")");
                if(_data->state == FutureState::FAILED) throw InvalidFutureException("Future failed! Cant get the result!");
                return _data->object.get();
            }

            /**
             * @param def Default return if failed or nullptr
             * @return
             */
            T& getR(T def) const {
                auto e = get();
                if(e != nullptr) return *e;
                return def;
            }

            T* waitAndGet(timespec* timeout = nullptr, uint32_t speed = 10) const {
                if(this->wait(timeout, speed)) return this->get();
                return nullptr;
            }

            void waitAndGet(std::function<void(T *)> fn, timespec *timeout = nullptr, uint32_t speed = 10) const {
                Future<T> copy(*this); //Copy this to ceep the data when maybe the lvalue get deleted
                if(copy.wait(timeout, speed))
                    fn(copy.get());
                else
                    fn(nullptr);
            }

            void waitAndGetR(std::function<void(T)> fn, T _default, timespec *timeout = nullptr, uint32_t speed = 10) const {
                return waitAndGet([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                });
            }

            void waitAndGetR(std::function<void(T &)> fn, T &_default, timespec *timeout = nullptr, uint32_t speed = 10) const {
                return waitAndGet([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                });
            }

            void waitAndGetLater(std::function<void(T *)> fn, timespec *timeout = nullptr, uint32_t speed = 10) const {
#ifdef  FUTURE_USE_PTHREAD
                #error Not implemented yet!
#else
                const Future<T, Deleter, Allocator> copy(*this); //Copy this to ceep the data when maybe the lvalue get deleted
                std::thread([copy, fn, timeout, speed](){
                    if(copy.wait(timeout, speed))
                        fn(copy.get());
                    else
                        fn(nullptr);
                }).detach();
#endif
            }

            void waitAndGetRLater(std::function<void(T &)> fn, T &_default, timespec *timeout = nullptr, uint32_t speed = 10) const {
                waitAndGetLater([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                });
            }

            void waitAndGetLater(std::function<void(T)> fn, T _default, timespec *timeout = nullptr, uint32_t speed = 10) const {
                waitAndGetLater([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                });
            }

            operator T*() const {
                return get();
            }

            operator T&() const {
                return getR(NULL);
            }
        private:
            std::shared_ptr<FutureHandleData<T>>_data = nullptr;
#ifdef EASY_DEBUG_SHARED_PTR
            FutureHandleData<T>* __data = nullptr;
#endif
    };

    template <typename T>
    Future<T> fail(){
        Future<T> instance;
        instance.failed();
        return instance;
    }

    class InvalidFutureException : public std::runtime_error {
        public:
            InvalidFutureException(std::string message) : InvalidFutureException(message.c_str(), message.length()){}
            InvalidFutureException(const char* message, size_t length = -1) : runtime_error("unexpected state") {
                if(length == -1) length = strlen(message);
                this->message = (char*) malloc(length);
                memcpy(this->message, message, length);

                std::string fullMessage = std::string() + "Invalid future state! (" + message + ")";
                this->whatMessage = (char*) malloc(fullMessage.length());
                memcpy(this->whatMessage, fullMessage.c_str(), fullMessage.length());
            }

            ~InvalidFutureException(){
                free(message);
                free(whatMessage);
            }

            virtual const char* what() const throw() {
                return whatMessage;
            }

        private:
            char* message;
            char* whatMessage;
    };
}