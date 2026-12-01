cmake_minimum_required(VERSION 3.16)

project(Bankai LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra)

add_library(namespaces STATIC src/namespaces.cpp)

target_include_directories(namespaces PUBLIC include)

add_executable(namespace_test tests/namespace_test.cpp)

target_link_libraries(namespace_test PRIVATE namespaces)

enable_testing()

add_test(NAME namespace_test COMMAND namespace_test)
