# The README's example as a project of its own, which gets the library as any other would.
cmake_minimum_required(VERSION 3.22)
project(orderbook_example LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(orderbook
        GIT_REPOSITORY https://github.com/FredrikJDahlberg/orderbook.git
        GIT_TAG        main) # better a commit, so that it stays the same
FetchContent_MakeAvailable(orderbook)

add_executable(example Example.cpp)
target_link_libraries(example PRIVATE orderbook::orderbook)
