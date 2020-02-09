#include "include/future2.h"

#include <thread>
#include <iostream>
#include <typeinfo>

template <typename T>
using future = threads::future<T, threads::impl::memory::default_delete<T>, threads::impl::memory::default_allocate<T>>;

template <size_t N>
struct test_struct {
    uint8_t data[N];
};

void test_allocators() {
    using stack_allocated_0 = future<test_struct<1024>>;
    using heap_allocated_0 = future<test_struct<1024>*>;
    using heap_allocated_1 = future<test_struct<0x10000>>;
    using heap_allocated_2 = future<test_struct<0x10000>*>;

    static_assert(stack_allocated_0::allocator_t::type == "stack");
    static_assert(stack_allocated_0::deleter_t::type == "stack");

    static_assert(heap_allocated_0::allocator_t::type == "heap");
    static_assert(heap_allocated_0::deleter_t::type == "heap");

    static_assert(heap_allocated_1::allocator_t::type == "heap");
    static_assert(heap_allocated_1::deleter_t::type == "heap");

    static_assert(heap_allocated_2::allocator_t::type == "heap");
    static_assert(heap_allocated_2::deleter_t::type == "heap");

    stack_allocated_0 _stack_allocated{};
    heap_allocated_0 _heap_allocated{};
    std::cout << "Size, stack: " << sizeof(_stack_allocated) << " heap: " << sizeof(_heap_allocated) << "\n";
}

struct S {
    S() { std::cout << "S()\n"; }
    S(int i) { std::cout << "S(" << i << ")\n"; }
    S(const S&) { std::cout << "S(const S&)\n"; }
    S(S&&) noexcept { std::cout << "S(S&&)\n"; }

    ~S() { std::cout << "~S()\n"; }

    S&operator=(const S&) {
        std::cout << "operator=(const S&)\n";
        return *this;
    }
    S&operator=(S&&) noexcept {
        std::cout << "operator=(S&&)\n";
        return *this;
    }

    char data[1024];
};

#include <optional>
#include <cassert>


threads::future_t<S*> some_future() {
    auto result = threads::make_execution_handle<S *>();
    return result.future();
}

int main() {
    std::cout << "Hello World" << std::endl;
    test_allocators();

    /*
    auto eh = threads::make_execution_handle<S>();
    std::cout << &*eh->future() << "\n";
    assert(eh->get_state() == threads::future_state::running);

    eh->success(S{1});
    std::cout << "x\n";
    eh->emplace_success(1);
    */

    threads::execution_handle_t<S*> eh{};
    {
        eh = threads::make_execution_handle<S *>();
        eh.future()->get_later([](const threads::future_t<S*>& future){
            std::cout << "later: " << future->get_state() << "\n";
        });
        eh.future()->get_later([]{
            std::cout << "later-2\n";
        });
        //eh.emplace_success(1);
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
    //eh.fail();

    std::cout << sizeof(std::optional<void*>) << "\n";
}