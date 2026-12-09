cmake_minimum_required(VERSION 3.15)
project(aino_package_consumer LANGUAGES CXX)

find_package(aino 0.5.4 REQUIRED CONFIG)
add_executable(aino_package_consumer main.cpp implementation.cpp)
target_link_libraries(aino_package_consumer PRIVATE aino::aino)
