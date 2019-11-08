#include <iostream>
#include <atomic>
#include <utility>
#include "include/ThreadPool.h"
#include "include/ThreadHelper.h"

using namespace std;
using namespace std::chrono;
using namespace threads;

void testThreadPool(){
    ThreadPool _pool{1};

    std::atomic<int> executeCount{0};
    auto start = system_clock::now();
    for(int index = 0; index < 10000; index++) {
	    _pool.execute([&executeCount]{
		    executeCount++;
	    });
    }

    //_pool.wait_for();
	_pool.wait_for();
    _pool.shutdown();
    cout << "end -> " << duration_cast<microseconds>(system_clock::now() - start).count() << endl;
    cout << "count -> " << executeCount << endl;
}

void testFuture() {
    threads::Future<long> future;
    std::thread([future]{
    	this_thread::sleep_for(chrono::milliseconds{100});
	    future.executionSucceed(2);
    });

	long def = 3;
	long num = future.waitAndGet(def, system_clock::now() + seconds(1));
	long& x = *future;
    cout << "result " << num << " - " << x << endl;
}

void testLasterExecute() {
    threads::Future<int> future;
    future.executionFailed("test");

    ThreadPool _pool{1};

    auto start = system_clock::now();

    for(int index = 0; index < 20; index++)
        _pool.execute([](){
	        this_thread::sleep_for(chrono::milliseconds{100});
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

    int index = 0;
    scheduler.schedule("test", [&scheduler, &index](){
        cout << "executed " << index << endl;
        index++;
    }, seconds(1), 5);

	this_thread::sleep_for(chrono::seconds{10});
}

struct Data {
    std::string buffer;

    Data(std::string buffer) : buffer(std::move(buffer)) {}
    virtual ~Data() { }
};

int main() {
    /*
	threads::set_global_error_handler([](auto error) {
        cerr << "Got thread error " << error << endl;
	    if(error == threads::ThreadError::SPAWN_FAILED)
	    	return threads::ThreadErrorAction::RAISE;
	    else
            return threads::ThreadErrorAction::IGNORE;
    });
     */
    /*
    for(int i = 0; i < 1000000; i++) {
        cout << i << endl;
        new threads::Thread([]{ threads::self::sleep_for(seconds(100000)); });
    }
     */
	testThreadPool();

	return 0;
}