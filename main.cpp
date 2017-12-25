#include <iostream>
#include <atomic>
#include "include/ThreadPool.h"
#include "include/future/CFuture.h"
#include "include/future/JobStatusHandler.h"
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

int main() {

    ThreadPool _pool{1};

    std::atomic<int> executeCount{0};
    auto start = system_clock::now();
    for(int index = 0; index < 20; index++)
        _pool.execute([&executeCount](){
            executeCount++;
            pthread_cancel(pthread_self());
        });

    _pool.wait_for();
    _pool.shutdown();
    cout << "end -> " << duration_cast<microseconds>(system_clock::now() - start).count() << endl;
    cout << "count -> " << executeCount << endl;
    return 0;
}