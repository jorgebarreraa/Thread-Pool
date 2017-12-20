#include <iostream>
#include "include/ThreadPool.h"
#include "include/future/CFuture.h"

using namespace std;

int main() {
    threads::ThreadPool pool{2};

    mutex lock;
    for(int i = 0; i < 100; i++)
        pool.execute([&, i](){
            lock_guard<mutex> l(lock);
            cout << "index " << i << endl;
        });

    {
        lock_guard<mutex> l(lock);
        cout << "Waiting for finish" << endl;
    }

    pool.waitFor();
    {
        lock_guard<mutex> l(lock);
        cout << "Finished" << endl;
    }
    return 0;
}