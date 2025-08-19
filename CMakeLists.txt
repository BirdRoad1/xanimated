cmake_minimum_required(VERSION 3.10)
project(xanimated)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)


add_executable(xanimated src/main.cpp src/shaders.cpp)
# find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
target_link_libraries(xanimated PRIVATE X11 GL avutil avformat avcodec swscale GLEW Xrandr)

target_compile_options(xanimated PRIVATE
    -ffunction-sections
    -fdata-sections
  )
  target_link_options(xanimated PRIVATE
    -Wl,--gc-sections
  )
  target_compile_options(xanimated PRIVATE -Os)
# target_link_libraries(xanimated PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)