#include <iostream>
#include "include/ThreadPool.h"
#include "include/Thread.h"
#include <unistd.h>
#include <thread>

using namespace std;

class TestClass {
    public:
        void add(){

        }
};

int main() {
    threads::Synchronized<int> counter;
    threads::ThreadPool pool(12);

    for(int i = 0;i < 1000 * 1000; i++)
        pool.execute([i, &counter](){
            //std::cout << "Index: " << i << std::endl;
            counter++;
            //pthread_cancel(pthread_self());
        });
    timespec time;
    pool.waitFor(nullptr, &time);

    std::cout << "Done! (Seconds: " << time.tv_sec << " ms: " << (time.tv_nsec / 1000 / 1000) << ")" << std::endl;
    cout << "Counter: " << counter << endl;
    return 0;
}