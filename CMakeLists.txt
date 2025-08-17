cmake_minimum_required(VERSION 3.10)
project(xanimated)

add_executable(xanimated src/main.cpp)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
target_link_libraries(xanimated PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)