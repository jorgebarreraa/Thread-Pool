cmake_minimum_required(VERSION 3.2)
project(ThreadPool)
set(CMAKE_CXX_STANDARD 17)

set(CMAKE_BUILD_TYPE Debug)
if(WIN32)
    add_definitions(-DWINDOWS)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /std:c++17")
else()
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++17 -fpermissive -fPIC")
endif()

macro(configure_msvc_runtime)
    if(MSVC)
        # Default to statically-linked runtime.
        if("${MSVC_RUNTIME}" STREQUAL "")
            set(MSVC_RUNTIME "static")
        endif()

        # Set compiler options.
        set(variables
                CMAKE_C_FLAGS_DEBUG
                CMAKE_C_FLAGS_MINSIZEREL
                CMAKE_C_FLAGS_RELEASE
                CMAKE_C_FLAGS_RELWITHDEBINFO
                CMAKE_CXX_FLAGS_DEBUG
                CMAKE_CXX_FLAGS_MINSIZEREL
                CMAKE_CXX_FLAGS_RELEASE
                CMAKE_CXX_FLAGS_RELWITHDEBINFO
                )
        if(${MSVC_RUNTIME} STREQUAL "static")
            foreach(variable ${variables})
                if(${variable} MATCHES "/MD")
                    string(REGEX REPLACE "/MD" "/MT" ${variable} "${${variable}}")
                endif()
            endforeach()
        else()
            foreach(variable ${variables})
                if(${variable} MATCHES "/MT")
                    string(REGEX REPLACE "/MT" "/MD" ${variable} "${${variable}}")
                endif()
            endforeach()
        endif()
    endif()
endmacro()
configure_msvc_runtime()

set(SOURCES src/ThreadPool.cpp src/JobStatusHandler.cpp src/Thread.cpp src/Scheduler.cpp src/Timer.cpp src/Future.cpp src/Mutex.cpp src/ThreadHelper.cpp)
set(HEADERS include/ThreadPool.h include/Thread.h include/Mutex.h include/Future.h include/JobStatusHandler.h include/Timer.h include/ThreadHelper.h)

# Create shared library
add_library(${PROJECT_NAME} SHARED ${SOURCES} ${HEADERS} include/future2.h main_futur2.cpp)
add_library(${PROJECT_NAME}Static STATIC ${SOURCES} ${HEADERS})

# Install library
install(TARGETS ${PROJECT_NAME} DESTINATION ${CMAKE_INSTALL_PREFIX}/lib)
install(TARGETS ${PROJECT_NAME}Static DESTINATION ${CMAKE_INSTALL_PREFIX}/lib)
install(FILES ${HEADERS} DESTINATION include/${PROJECT_NAME})

#Create test
option(BUILD_TESTS "Build tests/examples" OFF)
if(BUILD_TESTS)
    add_executable(${PROJECT_NAME}Test ${HEADERS} ${SOURCES} main.cpp)
    target_link_libraries(${PROJECT_NAME}Test rt)
    if(NOT WIN32)
        target_link_libraries(${PROJECT_NAME}Test pthread dl)
    endif()


    add_executable(${PROJECT_NAME}TestF2 ${HEADERS} ${SOURCES} main_futur2.cpp src/future2.cpp)
    if(NOT WIN32)
        target_link_libraries(${PROJECT_NAME}TestF2 pthread dl rt)
    endif()
endif()