#pragma once

#include <string>
#include <memory>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <condition_variable>
#include "Thread.h"

#define EASY_DEBUG_SHARED_PTR

namespace threads {
    namespace FutureState {
        enum {
            SUCCESS,
            FAILED,
            WORKING
        };

        static inline bool isResponseAvailable(int state){
            return state == SUCCESS || state == FAILED;
        }
    }

    template <typename Type>
    struct default_allocator {
        Type* operator()(Type&& ref){ return new Type(std::forward<Type&&>(ref)); }
    };

    class InvalidFutureException;

    namespace impl {
        template <typename T>
        struct FutureHandleData {
            public:
                std::unique_ptr<T> object = nullptr;
                std::mutex lock{};
                std::string errorMessage;
                std::condition_variable cv{};
                std::vector<std::function<void(T *)>> waiting;
                threads::Thread* laterExecutor = nullptr;
                int state = FutureState::WORKING;

                explicit FutureHandleData() = default;

                ~FutureHandleData() {
                    if(laterExecutor) {
                        if(laterExecutor->operator==(threads::self::id())) laterExecutor->join();
                        else laterExecutor->detach();
                    }
                    delete laterExecutor;
                }
        };
    }


    template <typename T, typename Deleter = std::default_delete<T>, typename Allocator = default_allocator<T>>
    class Future {
        public:
            static Future<T, Deleter, Allocator> failedInstance(){
                Future<T, Deleter, Allocator> res;
                res.executionFailed();
                return res;
            }

        public:
            Future(const Future<T, Deleter, Allocator>& ref) : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future(const Future<T, Deleter, Allocator>&& ref) noexcept : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            explicit Future() : _data(new impl::FutureHandleData<T>()) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            explicit Future(T object) : Future(Allocator()(object)){
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            explicit Future(T* object) : Future() {
                this->executionSucceed(object);
            }

            ~Future() = default;

            Future<T, Deleter, Allocator>& operator=(const Future<T, Deleter, Allocator>& ref){
                _data = ref._data;
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
                return *this;
            };

            void executionSucceed(T obj, Allocator allocator = Allocator()) const {
                this->executionSucceed(allocator(std::forward<T&&>(obj)));
            }

            void executionSucceed(T* ptr, Deleter deleter = Deleter()) const {
                std::lock_guard<std::mutex> lock(_data->lock);

                if(FutureState::isResponseAvailable(_data->state))
                    throw InvalidFutureException("Already have a result!");
                _data->object = std::unique_ptr<T>(ptr, deleter);
                _data->state = FutureState::SUCCESS;
                _data->cv.notify_all();
            }

            void executionSucceed(nullptr_t) const {
                std::lock_guard<std::mutex> lock(_data->lock);
                if(FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Already having a result!");
                _data->state = FutureState::SUCCESS;
                _data->cv.notify_all();
            }

            void executionFailed(std::string errorMessage = "") const {
                std::lock_guard<std::mutex> lock(_data->lock);

                if(FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Already having a result!");
                _data->state = FutureState::FAILED;
                _data->errorMessage = errorMessage;
                _data->cv.notify_all();
            }

            std::string errorMegssage() const {
                return _data->errorMessage;
            }

            int state() const {
                return _data->state;
            }

            bool succeeded() const {
                return _data->state == FutureState::SUCCESS;
            }

            bool failed() const {
                return _data->state == FutureState::FAILED;
            }

            bool empty() const {
                return get() == nullptr;
            }


#define TIMEOUT const std::chrono::time_point<std::chrono::system_clock>& timeout = std::chrono::time_point<std::chrono::system_clock>()
            bool wait(TIMEOUT) const {

                std::unique_lock<std::mutex> lock(_data->lock);
                if(timeout.time_since_epoch().count() > 0)
                    return _data->cv.wait_until(lock, timeout, [&](){
                        return FutureState::isResponseAvailable(_data->state);
                    });
                else
                    _data->cv.wait(lock, [&](){
                        return FutureState::isResponseAvailable(_data->state);
                    });
                return FutureState::isResponseAvailable(_data->state);
            }

            T* get() const {
                std::lock_guard<std::mutex> lock(_data->lock);
                if(!FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Still working (State: "+std::to_string(_data->state)+")");
                if(_data->state == FutureState::FAILED) throw InvalidFutureException("Future failed! Cant get the result!");
                return _data->object.get();
            }

            T& getR(T& def) const {
                auto e = get();
                if(e != nullptr) return *e;
                return def;
            }

            T* waitAndGet(TIMEOUT) const {
                if(this->wait(timeout)) return this->succeeded() ? this->get() : nullptr;
                return nullptr;
            }

            T waitAndGet(T _default, TIMEOUT) const {
                if(this->wait(timeout)) return this->succeeded() ? *this->get() : _default;
                return _default;
            }

            T& waitAndGetR(T& _default, TIMEOUT) const {
                if(this->wait(timeout)) return this->succeeded() ? *this->get() : _default;
                return _default;
            }

            void waitAndGetLater(std::function<void(T *)> fn, TIMEOUT) const {
                std::lock_guard<std::mutex> lock(_data->lock);
                Future<T, Deleter, Allocator> copy(*this); //Copy this to keep the data when maybe the lvalue get deleted
                if(timeout.time_since_epoch().count() == 0){
                    if(!_data->laterExecutor){
                        _data->laterExecutor = new threads::Thread(THREAD_SAVE_OPERATIONS | THREAD_EXECUTE_LATER, [copy](){
                            copy.wait();

                            decltype(copy._data->waiting) fnCopy;
                            {
                                std::lock_guard<std::mutex> l(copy._data->lock);
                                fnCopy = copy._data->waiting;
                                copy._data->waiting.clear();
                            }
                            for(const auto& f : fnCopy)
                                f(copy.succeeded() ? (copy.get()) : (nullptr));
                        });
                        _data->laterExecutor->name("future listener").execute();
                    }
                    _data->waiting.push_back(fn);
                } else {
                    std::thread([copy, fn, timeout](){
                        if(copy.wait(timeout))
                            fn(copy.succeeded() ? (copy.get()) : (nullptr));
                        else
                            fn(nullptr);
                    }).detach();
                }
            }

            void waitAndGetRLater(std::function<void(T&)> fn,T& _default, TIMEOUT) const {
                waitAndGetLater([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                }, timeout);
            }

            void waitAndGetLater(std::function<void(T)> fn, T _default, TIMEOUT) const {
                waitAndGetLater([fn, _default](T *obj) {
                    if (obj) fn(*obj);
                    else fn(_default);
                }, timeout);
            }

            operator T*() const {
                return get();
            }

            operator T&() const {
                T def;
                return getR(def);
            }

            void waitForLaterExecute() const {
                _data->lock.lock();
                auto thread = _data->laterExecutor;
                _data->lock.unlock();
                if(thread) thread->join();
            }
        private:
            std::shared_ptr<impl::FutureHandleData<T>>_data = nullptr;
#ifdef EASY_DEBUG_SHARED_PTR
            impl::FutureHandleData<T>* __data = nullptr;
#endif
    };

#undef TIMEOUT

    class InvalidFutureException : public std::runtime_error {
        public:
            explicit InvalidFutureException(const std::string &message) : InvalidFutureException(message.c_str(), message.length()){}
            explicit InvalidFutureException(const char* message, size_t length = 0) : runtime_error("unexpected state") {
                if(length == 0) length = strlen(message);
                this->message = (char*) malloc(length);
                memcpy(this->message, message, length);

                std::string fullMessage = std::string() + "Invalid future state! (" + message + ")";
                this->whatMessage = (char*) malloc(fullMessage.length());
                memcpy(this->whatMessage, fullMessage.c_str(), fullMessage.length());
            }

            ~InvalidFutureException() override {
                free(message);
                free(whatMessage);
            }

            const char* what() const throw() override {
                return whatMessage;
            }
        private:
            char* message;
            char* whatMessage;
    };
}