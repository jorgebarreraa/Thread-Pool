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

set(SOURCES src/ThreadPool.cpp src/JobStatusHandler.cpp src/Thread.cpp src/Scheduler.cpp src/Timer.cpp src/Future.cpp src/Mutex.cpp)
set(HEADERS include/ThreadPool.h include/Thread.h include/Mutex.h include/Future.h include/JobStatusHandler.h include/Timer.h)

# Create shared library
add_library(${PROJECT_NAME} SHARED ${SOURCES} ${HEADERS})
add_library(${PROJECT_NAME}Static STATIC ${SOURCES} ${HEADERS})

# Install library
install(TARGETS ${PROJECT_NAME} DESTINATION ${CMAKE_INSTALL_PREFIX}/lib)
install(TARGETS ${PROJECT_NAME}Static DESTINATION ${CMAKE_INSTALL_PREFIX}/lib)
install(FILES ${HEADERS} DESTINATION include/${PROJECT_NAME})

#Create test
add_executable(${PROJECT_NAME}Test ${HEADERS} ${SOURCES} main.cpp)
if(NOT WIN32)
    target_link_libraries(${PROJECT_NAME}Test pthread dl)
endif()