#pragma once

#include <string>
#include <memory>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <condition_variable>
#include <map>
#include <deque>
#include "Thread.h"
#include "Mutex.h"

#define EASY_DEBUG_SHARED_PTR

namespace threads {
	class ThreadPool;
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
        struct FutureHandleData {
            public:
		        int state = FutureState::WORKING;
                std::unique_ptr<void, std::function<void(void*)>> result = nullptr;
                std::string errorMessage;

		        std::mutex lock;
		        std::condition_variable waitCondition;
		        std::deque<std::pair<uintptr_t, std::function<void(void*)>>> asyncWait;

                explicit FutureHandleData() {
	                //std::cout << "[Future] Data allocated!" << std::endl;
                }

                ~FutureHandleData() {
                    if(!asyncWait.empty())
                        std::cerr << "[Future] Deleting future handle, but still having some entries which waits task!" << std::endl;
                }

		        void triggerWaiters(std::shared_ptr<impl::FutureHandleData>);
		        void addTimedWaiter(const std::function<void(void*)>&, const std::chrono::system_clock::time_point&);
        };

	    extern ThreadPool* waitPool;
    }


    template <typename T, typename Deleter = std::default_delete<T>, typename Allocator = default_allocator<T>>
    class Future {
        public:
            static Future<T, Deleter, Allocator> failedInstance(){
                Future<T, Deleter, Allocator> res;
                res.executionFailed();
                return res;
            }

		    template <typename TResult>
            static Future<T, Deleter, Allocator> succeededInstance(TResult result){
			    Future<T, Deleter, Allocator> res;
			    res.executionSucceed(std::forward(result));
			    return res;
		    }
        public:
            Future(const Future<T, Deleter, Allocator>& ref) : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            Future(Future<T, Deleter, Allocator>&& ref) noexcept : _data(ref._data) {
#ifdef EASY_DEBUG_SHARED_PTR
                __data = _data.get();
#endif
            }

            explicit Future() : _data(new impl::FutureHandleData()) {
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
	            //TODO implement deleter
                _data->result = std::unique_ptr<void, std::function<void(void*)>>((int*) ptr, [](void* ptr) {
                    if(!ptr) return;
                    delete (T*) ptr;
                });
                _data->state = FutureState::SUCCESS;
	            _data->triggerWaiters(this->_data);
            }

            void executionSucceed(nullptr_t) const {
	            std::lock_guard<std::mutex> lock(_data->lock);
                if(FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Already having a result!");
                _data->state = FutureState::SUCCESS;
	            _data->triggerWaiters(this->_data);
            }

            void executionFailed(const std::string& errorMessage = "") const {
	            std::lock_guard<std::mutex> lock(_data->lock);
                if(FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Already having a result!");
                _data->state = FutureState::FAILED;
                _data->errorMessage = errorMessage;
	            _data->triggerWaiters(this->_data);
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


#define TIMEOUT const std::chrono::system_clock::time_point& timeout = std::chrono::system_clock::time_point()
            bool wait(TIMEOUT) const {
	            std::unique_lock<std::mutex> lock(_data->lock);

                if(timeout.time_since_epoch().count() > 0)
                    return _data->waitCondition.wait_until(lock, timeout, [&](){
                        return FutureState::isResponseAvailable(_data->state);
                    });
                else
                    _data->waitCondition.wait(lock, [&](){
                        return FutureState::isResponseAvailable(_data->state);
                    });
                return FutureState::isResponseAvailable(_data->state);
            }

            T* get() const {
                std::lock_guard<std::mutex> lock(_data->lock);
                if(!FutureState::isResponseAvailable(_data->state)) throw InvalidFutureException("Still working (State: "+std::to_string(_data->state)+")");
                if(_data->state == FutureState::FAILED) throw InvalidFutureException("Future failed! Cant get the result!");
                return (T*) _data->result.get();
            }

		    T getValue(T fallback = T()) const {
			    auto e = get();
			    if(e != nullptr) return *e;
			    return fallback;
		    }

            T* waitAndGet(TIMEOUT) const {
                if(this->wait(timeout)) return this->succeeded() ? this->get() : nullptr;
                return nullptr;
            }

            T waitAndGet(T _default = T(), TIMEOUT) const {
                if(this->wait(timeout)) return this->succeeded() ? *this->get() : _default;
                return _default;
            }

            void waitAndGetLater(const std::function<void(T*)>& fn, TIMEOUT) const {
                std::unique_lock<std::mutex> lock(_data->lock);
	            if(_data->state != FutureState::WORKING) {
		            lock.unlock();
		            fn((T*) _data->result.get());
		            return;
	            }
                Future<T, Deleter, Allocator> copy(*this); //Copy this to keep the data when maybe the lvalue get deleted

	            auto task = [fn](void* res) { fn((T*) res); };
                if(timeout.time_since_epoch().count() == 0) {
                    _data->asyncWait.push_back({0, task});
                } else {
	                _data->addTimedWaiter(task, timeout);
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

		    T&operator*() const {
			    return *get();
		    }

		    operator T*() const {
                return get();
            }

		    operator T&() const {
			    return *this->get();
            }
        private:
            std::shared_ptr<impl::FutureHandleData>_data = nullptr;
#ifdef EASY_DEBUG_SHARED_PTR
            impl::FutureHandleData* __data = nullptr;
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