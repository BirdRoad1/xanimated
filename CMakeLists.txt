cmake_minimum_required(VERSION 3.10)
project(xanimated)

set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -s")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -s")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

add_executable(xanimated src/main.cpp src/shaders.cpp src/codec.cpp)

target_include_directories(xanimated PRIVATE ffmpeg/)
target_link_libraries(xanimated PRIVATE
X11
GL
va
drm
va-x11
va-drm
${PROJECT_SOURCE_DIR}/ffmpeg/libavcodec/libavcodec.a
${PROJECT_SOURCE_DIR}/ffmpeg/libavformat/libavformat.a
${PROJECT_SOURCE_DIR}/ffmpeg/libswscale/libswscale.a
${PROJECT_SOURCE_DIR}/ffmpeg/libavutil/libavutil.a
z
GLEW
Xrandr)

target_compile_options(xanimated PRIVATE
-ffunction-sections
-fdata-sections
)
target_link_options(xanimated PRIVATE
-Wl,--gc-sections
)
target_compile_options(xanimated PRIVATE -Os)