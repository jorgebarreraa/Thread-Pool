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

    auto taskA = _pool.executeLater([start]{
        cout << "Later A!" << endl;
        auto end = system_clock::now();
        cout << "needed time 1: " << duration_cast<milliseconds>(end - start).count() << endl;
    }, system_clock::now() + seconds(2));

    _pool.executeLater([start]{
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
    threads::Scheduler scheduler{1};

	auto start = system_clock::now();
    for(int i = 1; i < 10; i++) {
	    scheduler.schedule("test_" + to_string(i), [&scheduler, start, i]{
	    	auto diff = duration_cast<milliseconds>(system_clock::now() - start).count();
	    	if(diff % (100 * i) != 0) {
	    		std::cout << "Time diff: " << (diff % (100 * i)) << "\n";
	    	}
	    }, milliseconds(100 * i), 50);
    }
    int index = 0;
    scheduler.schedule("test", [&scheduler, &index, start](){
        cout << "executed 0:" << index << ": " << duration_cast<milliseconds>(system_clock::now() - start).count() << endl;
        index++;
    }, milliseconds(500), 5);

	scheduler.schedule("test1", [&scheduler, &index, start](){
		cout << "executed 1:" << index << ": " << duration_cast<milliseconds>(system_clock::now() - start).count() << endl;
		index++;
	}, milliseconds(500), 5);

	scheduler.schedule("test2", [&scheduler, &index, start](){
		cout << "executed 2:" << index << ": " << duration_cast<milliseconds>(system_clock::now() - start).count() << endl;
		index++;
	}, milliseconds(1000), 5);

	scheduler.schedule("test3", [&scheduler, &index, start](){
		cout << "executed 3:" << index << ": " << duration_cast<milliseconds>(system_clock::now() - start).count() << endl;
		index++;
	}, milliseconds(500));
	this_thread::sleep_for(chrono::seconds{1000});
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
	//testThreadPool();
	//testLasterExecute();
	testScheduler();

	return 0;
}