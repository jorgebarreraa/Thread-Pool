#include <iostream>
#include <atomic>
#include "include/ThreadPool.h"
//#include "include/Debug.h"

using namespace std;
using namespace std::chrono;
using namespace threads;


void testThread(){
    cout << "Hello world :)" << endl;
    Thread thread([](){
        //std::this_thread::sleep_for(seconds(1));
        cout << "done" << endl;
        cout << "Hello world :)" << endl;
        // dbg::fail("test", "test");
    });

    auto start = system_clock::now();
    cout << " join state -> " << thread.join() << endl;
    auto end = system_clock::now();
    cout << "Required time -> " << duration_cast<microseconds>(end - start).count() << endl;
}

void testThreadPool(){
    ThreadPool _pool{1};

    std::atomic<int> executeCount{0};
    auto start = system_clock::now();
    for(int index = 0; index < 20; index++)
        _pool.execute([&executeCount](){
            executeCount++;
        });

    _pool.wait_for();
    _pool.shutdown();
    cout << "end -> " << duration_cast<microseconds>(system_clock::now() - start).count() << endl;
    cout << "count -> " << executeCount << endl;
}

void testFuture(){
    threads::Future<int> future;
    Thread([future](){
        usleep(1000);
        future.executionSucceed(2);
    });

    int def = 3;
    int& num = future.waitAndGetR(def, system_clock::now() + seconds(1));
    int& x = future;
    cout << "result " << num << " - " << x << endl;
}

void testLasterExecute() {
    threads::Future<int> future;
    future.executionFailed("test");

    ThreadPool _pool{1};

    auto start = system_clock::now();

    for(int index = 0; index < 20; index++)
        _pool.execute([](){
            usleep(100 * 1000);
            cout << "Executed!" << endl;
        });

    _pool.execute<int>([]() {
        cout << "execute last task" << endl;
        return 12;
    }).waitAndGetLater([=](int value){
        cout << "got value -> " << value << endl;
        auto end = system_clock::now();
        cout << "needed time: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, -1);

    auto taskA = _pool.executeLater([start](){
        cout << "Later A!" << endl;
        auto end = system_clock::now();
        cout << "needed time 1: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, system_clock::now() + seconds(2));

    _pool.executeLater([start](){
        cout << "Later B!" << endl;
        auto end = system_clock::now();
        cout << "needed time 4: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, system_clock::now() + seconds(4));


    _pool.cancelExecute(taskA);
    cout << "waiting" << endl;
    _pool.wait_for();
    auto end = system_clock::now();
    cout << "needed time 2: " << duration_cast<milliseconds>(end - start).count() << endl;

    cout << "Succeed!" << endl;
}

void testScheduler() {
    threads::Scheduler scheduler(4);

    threads::Mutex lock;
    {
        threads::Mutex* x = nullptr;
        threads::MutexLock xy(x);
    }

    int index = 0;
    scheduler.schedule("test", [&scheduler, &index](){
        cout << "executed " << index << endl;
        index++;
    }, seconds(1), 5);

    threads::self::sleep_for(seconds(10));
}

void testJoinTimeouit() {
	threads::Thread base([](){ threads::self::sleep_for(seconds(10)); });

	auto beg = system_clock::now();
	assert(base.join(seconds(6)) == ETIMEDOUT);
	auto end = system_clock::now();

	assert(end - beg > seconds(5) && end - beg < seconds(7));

    assert(base.join(seconds(6)) == 0);
}

int main() {
	testJoinTimeouit();

	/*
    threads::Scheduler scheduler(4);

    threads::Mutex lock;
    {
        threads::Mutex* x = nullptr;
        threads::MutexLock xy(x);
    }

    int index = 0;
    scheduler.schedule("test", [&scheduler, &index](){
        cout << "executed " << index << endl;
        index++;
        threads::self::sleep_for(seconds(1) + milliseconds(4));
        cout << "freed!" << endl;
    }, seconds(1), 5);

    threads::self::sleep_for(seconds(10));
    */
    return 0;
}