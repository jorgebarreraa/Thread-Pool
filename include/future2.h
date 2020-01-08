#pragma once

#include <deque>
#include <memory>
#include <assert.h>
#include <functional>
#include <string_view>
#include <condition_variable>

namespace threads {
    template <typename, typename, typename>
    class execution_handle;

    template <typename, typename, typename>
    class future;

    class future_exception : public std::exception{ };
    class future_already_finished : public future_exception { };
    class future_not_finished : public future_exception { };
    class future_not_finished_successfully : public future_exception { };
    class empty_execution_handle : public future_exception { };

    struct future_state {
        enum value_t {
            running = 0,
            finished = 1,
            failed = 2
        };

        constexpr static std::string_view names[3] = {"running", "finished", "failed"};
        constexpr static std::string_view name(const value_t& val) {
            if(val >= 3)
                return "unknown";
            return names[val];
        }
    };

    struct later_callback_invokation {
        enum value_t : uint8_t {
            async,
            sync
        };
    };

    namespace impl {
        namespace memory {
            template <typename T, class _enabled = void>
            struct default_allocate;

            template <typename T>
            using is_heap_allocated = std::bool_constant<
                    std::is_pointer<T>::value ||
                    (sizeof(T) > 0xFFFF) /* do not allocate too big data on the stack */
            >;

            template <typename T>
            /* heap allocation */
            struct default_allocate<T, typename std::enable_if<is_heap_allocated<T>::value>::type> {
                constexpr static std::string_view type{"heap"};

                template <typename... Args>
                std::remove_cv_t<T> operator()(Args&&... args) {
                    return new std::remove_pointer_t<std::remove_cv_t<T>>{std::forward<Args>(args)...};
                }
            };

            template <typename T>
            /* stack allocation */
            struct default_allocate<T, typename std::enable_if<!is_heap_allocated<T>::value>::type> {
                constexpr static std::string_view type{"stack"};

                template <typename... Args>
                void operator()(std::remove_cv_t<T>& address, Args&&... arguments) {
                    new (&address) T(arguments...);
                }
            };

            template <typename T, class _enabled = void>
            struct default_delete;

            template <typename T>
            /* heap deallocation */
            struct default_delete<T, typename std::enable_if<is_heap_allocated<T>::value>::type> {
                constexpr static std::string_view type{"heap"};

                void operator()(std::remove_cv_t<T> ptr) {
                    delete ptr;
                }
            };

            template <typename T>
            /* stack deallocation */
            struct default_delete<T, typename std::enable_if<!is_heap_allocated<T>::value>::type> {
                constexpr static std::string_view type{"stack"};

                void operator()(std::remove_cv_t<T>& data) {
                    data.~T();
                }
            };

            template <typename T, typename Deleter, typename Allocator, class _enabled = void>
            struct storage_t;

            template <typename T, typename Deleter, typename Allocator>
            /* heap storage */
            struct storage_t<T, Deleter, Allocator, typename std::enable_if<is_heap_allocated<T>::value, void>::type> {
                std::remove_cv_t<T> data{nullptr};
                T* data_ptr() { return &this->data; }
                const T* data_ptr() const { return &this->data; }

                void assign(T&& value) {
                    Deleter()(this->data);
                    this->data = std::forward<T>(value);
                }

                template <typename... Args>
                void emplace(Args&&... args) {
                    Deleter()(this->data);
                    this->data = Allocator()(std::forward<Args&&>(args)...);
                }

                storage_t() = default;
                ~storage_t() {
                    Deleter()(this->data);
                }
            };

            template <typename T, typename Deleter, typename Allocator>
            /* stack storage */
            struct storage_t<T, Deleter, Allocator, typename std::enable_if<!is_heap_allocated<T>::value, void>::type> {
                template <typename T>
                union aligned_storage {
                    unsigned char dummy;
                    std::remove_cv_t<T> value;

                    constexpr aligned_storage() noexcept : dummy{} {};
                    ~aligned_storage() {}
                };

                bool constructed{false};
                aligned_storage<T> internal{};

                T* data_ptr() { return &this->internal.value; }
                const T* data_ptr() const { return &this->internal.value; }

                void assign(T&& value) {
                    if(!this->constructed)
                        Allocator()(this->internal.value);
                    this->internal.value = std::forward<T>(value);
                    this->constructed = true;
                }

                template <typename... Args>
                void emplace(Args&&... args) {
                    if(this->constructed)
                        Deleter()(this->internal.value);
                    Allocator()(this->internal.value, std::forward<Args&&>(args)...);
                    this->constructed = true;
                }

                ~storage_t() {
                    if(this->constructed)
                        Deleter()(this->internal.value);
                }
            };
        }

        class future_base : public std::enable_shared_from_this<future_base> {
        public:
            [[nodiscard]] future_state::value_t get_state() const noexcept { return this->_state; }
            [[nodiscard]] bool valid() const noexcept { return this->_state == future_state::finished; }
            [[nodiscard]] bool running() const noexcept { return this->_state == future_state::running; }

            void wait() const {
                auto ref_self = this->shared_from_this();
                if(!this->running()) return;

                std::unique_lock lock{this->mutex};
                this->cv.wait(lock, [&]{
                    return this->_state == future_state::running;
                });
            }

            template <typename Unit>
            [[nodiscard]] bool wait_for(const std::chrono::duration<Unit>& duration) const {
                auto ref_self = this->shared_from_this();
                if(!this->running()) return;

                std::unique_lock lock{this->mutex};
                return this->cv.wait_for(lock, duration, [&]{
                    return this->_state == future_state::running;
                });
            }

            template <typename Unit, typename Clock>
            [[nodiscard]] bool wait_until(const std::chrono::time_point<Unit, Clock>& timeout) const {
                auto ref_self = this->shared_from_this();
                if(!this->running()) return;

                std::unique_lock lock{this->mutex};
                return this->cv.wait_until(lock, timeout, [&]{
                    return this->_state == future_state::running;
                });
            }
        protected:
            future_state::value_t _state{future_state::running};
            mutable std::mutex mutex{};
            mutable std::condition_variable cv{};
        };

        void schedule_callback(const std::function<void()>& /* callback */);
    }

    template <typename T,  typename Deleter, typename Allocator>
    class future : public impl::future_base {
        template <typename, typename, typename>
        friend class execution_handle;
    public:
        using allocator_t = Allocator;
        using deleter_t = Deleter;
        using later_callback_t = std::function<void(const std::shared_ptr<future<T, Deleter, Allocator>>&)>;

        const T& get() const {
            this->ensure_successful_finish();
            return *this->data.data_ptr();
        }

        T& get() {
            this->ensure_successful_finish();
            return *this->data.data_ptr();
        }

        const T* get_ptr() const {
            this->ensure_successful_finish();
            return this->data.data_ptr();
        }

        T* get_ptr() {
            this->ensure_successful_finish();
            return this->data.data_ptr();
        }

        void get_later(const std::function<void()>& callback) const {
            std::lock_guard lock{this->mutex};
            this->callbacks.push_back([callback](const auto&) { callback(); });
        }

        void get_later(const later_callback_t& callback) const {
            std::lock_guard lock{this->mutex};
            this->callbacks.push_back(callback);
        }

        future() = default;
        explicit future(later_callback_invokation::value_t icfg) : callback_invokation_configuration{icfg} {}
        future(const future&) = delete;
        future(future&&) = default;
    protected:
        void ensure_successful_finish() {
            if(this->running())
                throw future_not_finished{};

            if(this->_state != future_state::finished)
                throw future_not_finished_successfully{};
        }

        void execute_finish(future_state::value_t state) {
            std::unique_lock lock{this->mutex};
            this->_state = state;
            this->cv.notify_all();
            auto cbs = std::move(this->callbacks);
            lock.unlock();

            auto self = std::static_pointer_cast<future<T, Deleter, Allocator>>(this->shared_from_this());
            assert(self);
            if(this->callback_invokation_configuration == later_callback_invokation::async) {
                for(const auto& callback : cbs)
                    impl::schedule_callback([callback, self]{
                        callback(self);
                    });
            } else {
                for(const auto& callback : cbs)
                    callback(self);
            }
        }

        later_callback_invokation::value_t callback_invokation_configuration{later_callback_invokation::sync};
        mutable std::deque<later_callback_t> callbacks;
        impl::memory::storage_t<T, Deleter, Allocator> data{};
    };

    template <typename T, typename Deleter = impl::memory::default_delete<T>, typename Allocator = impl::memory::default_allocate<T>>
    using future_t = std::shared_ptr<future<T, Deleter, Allocator>>;

    template <typename T, typename Deleter, typename Allocator>
    class execution_handle {
        template <typename T, typename Deleter, typename Allocator>
        friend execution_handle<T, Deleter, Allocator> make_execution_handle(later_callback_invokation::value_t);
    public:
        void valid() const {return !!this->_future; }

        void fail() {
            if(!this->_future) throw empty_execution_handle{};
            if(this->_future->_state != future_state::running)
                throw future_already_finished{};
            this->_future->execute_finish(future_state::failed);
        }

        void success(T&& object) {
            if(!this->_future) throw empty_execution_handle{};
            if(this->_future->_state != future_state::running)
                throw future_already_finished{};
            this->_future->data.assign(std::forward<T>(object));
            this->_future->execute_finish(future_state::finished);
        }

        template <typename... Args>
        void emplace_success(Args&&... args) {
            if(!this->_future) throw empty_execution_handle{};
            if(this->_future->_state != future_state::running)
                throw future_already_finished{};
            this->_future->data.emplace(std::forward<Args>(args)...);
            this->_future->execute_finish(future_state::finished);
        }

        [[nodiscard]] threads::future_t<T, Deleter, Allocator> future() const {
            if(!this->_future) throw empty_execution_handle{};
            return this->_future;
        }

        [[nodiscard]] operator bool() const { return this->valid(); }

        execution_handle<T, Deleter, Allocator>&operator=(execution_handle<T, Deleter, Allocator>&& other) {
            this->_future = std::move(other._future);
            return *this;
        }

        execution_handle() = default;
        execution_handle(const execution_handle&) = delete;
        execution_handle(execution_handle&&) = default;
        ~execution_handle() {
            if(this->_future && this->_future->_state == future_state::running)
                this->fail();
        }
    private:
        future_t<T, Deleter, Allocator> _future{};
        execution_handle(future_t<T, Deleter, Allocator> future) : _future{std::move(future)} {}
    };

    template <typename T, typename Deleter = impl::memory::default_delete<T>, typename Allocator = impl::memory::default_allocate<T>>
    using execution_handle_t = execution_handle<T, Deleter, Allocator>;

    template <typename T, typename Deleter = impl::memory::default_delete<T>, typename Allocator = impl::memory::default_allocate<T>>
    execution_handle<T, Deleter, Allocator> make_execution_handle(
            later_callback_invokation::value_t invokation_configuration = later_callback_invokation::sync) {
        return execution_handle<T, Deleter, Allocator>{std::make_shared<threads::future<T, Deleter, Allocator>>(invokation_configuration)};
    }
}