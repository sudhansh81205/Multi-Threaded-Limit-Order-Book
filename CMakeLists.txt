cmake_minimum_required(VERSION 3.16)
project(MultiThreadedLimitOrderBook LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_library(lob_core STATIC
    Logger.cpp
    OrderBook.cpp
    MatchingEngine.cpp
)
target_include_directories(lob_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lob_core PUBLIC Threads::Threads)

if(MSVC)
    target_compile_options(lob_core PUBLIC /W4)
else()
    target_compile_options(lob_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

if(MINGW)
    # Link libstdc++, libgcc, and winpthread statically so built .exe files run
    # standalone without picking up incompatible DLLs from other MinGW installs on PATH.
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

add_executable(order_book_engine main.cpp)
target_link_libraries(order_book_engine PRIVATE lob_core)

add_executable(order_book_server
    Server.cpp
    server_main.cpp
)
target_link_libraries(order_book_server PRIVATE lob_core)
if(WIN32)
    target_link_libraries(order_book_server PRIVATE ws2_32)
endif()

enable_testing()
add_executable(order_book_tests tests/test_engine.cpp)
target_link_libraries(order_book_tests PRIVATE lob_core)
add_test(NAME LimitOrderBookTests COMMAND order_book_tests)
set_tests_properties(LimitOrderBookTests PROPERTIES TIMEOUT 60)

# Python is only needed for the HTTP integration tests, never for the server.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME HttpIntegrationTests
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_server.py
            --server $<TARGET_FILE:order_book_server>
            --web ${CMAKE_CURRENT_SOURCE_DIR}/web)
    set_tests_properties(HttpIntegrationTests PROPERTIES TIMEOUT 90)
endif()
