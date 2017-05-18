#include <iostream>
#include "include/ThreadPool.h"
#include <unistd.h>

using namespace std;
int main() {
    /*
    threads::ThreadPool pool(10);

    for(int i = 0;i < 10; i++)
        pool.execute([i](){ std::cout << "Index: " << i << std::endl; });

    timespec time;
    pool.waitFor(nullptr, &time);

    std::cout << "Done! (Seconds: " << time.tv_sec << " ms: " << (time.tv_nsec / 1000 / 1000) << ")" << std::endl;
     */

    threads::RepeatingTaskPool pool(10);
    int counter = 0;
    pool.execute("test", [&counter](){
        cout << "Invoked me ("<<counter++<<")" << endl;
    }, 100000, {0, 1/*000 * 1000*/});
    usleep(1000 * 1000 * 1);
    cout << "Task count: " << pool.getTaskCount() << endl;
    return 0;
}