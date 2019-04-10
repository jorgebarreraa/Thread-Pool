#include <string>
#include <sstream>
#include "../include/Mutex.h"

#ifndef WIN32
    #include <dlfcn.h>
    #include <cxxabi.h>
    #include <execinfo.h>

    using namespace std;
    std::string Backtrace(int skip = 1)
    {
        void* callstack[128];
        const int nMaxFrames = sizeof(callstack) / sizeof(callstack[0]);
        int nFrames = backtrace(callstack, nMaxFrames);

        std::ostringstream trace_buf;
        for (int i = skip; i < nFrames; i++) {
            trace_buf << callstack[i] << endl;
        }
        return trace_buf.str();
    }

    std::string threads::impl::bt() {
        return ""; //Backtrace();
    }
#endif