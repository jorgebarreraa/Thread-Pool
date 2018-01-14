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

int main() {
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

    _pool.executeLater([start](){
        cout << "Later A!" << endl;
        auto end = system_clock::now();
        cout << "needed time 1: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, system_clock::now() + seconds(2));

    _pool.executeLater([start](){
        cout << "Later B!" << endl;
        auto end = system_clock::now();
        cout << "needed time 4: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, system_clock::now() + seconds(4));


    cout << "waiting" << endl;
    _pool.wait_for();
    auto end = system_clock::now();
    cout << "needed time 2: " << duration_cast<milliseconds>(end - start).count() << endl;

    cout << "Succeed!" << endl;
    return 0;
}