#include <iostream>
#include "include/ThreadPool.h"
#include "include/future/CFuture.h"
#include "include/future/JobStatusHandler.h"
//#include "include/Debug.h"

using namespace std;
using namespace std::chrono;
using namespace threads;

std::string GetLastErrorAsString()
{
    //Get the error message, if any.
    DWORD errorMessageID = ::GetLastError();
    if(errorMessageID == 0)
        return std::string(); //No error message has been recorded

    LPSTR messageBuffer = nullptr;
    size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                 NULL, errorMessageID, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL);

    std::string message(messageBuffer, size);

    //Free the buffer.
    LocalFree(messageBuffer);

    return message;
}

int main() {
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