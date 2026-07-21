cmake_minimum_required(VERSION 3.10)
project(BatVision)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# OpenCV
set(OpenCV_DIR "C:/Users/marco/Downloads/opencv/build/x64/vc16/lib")
find_package(OpenCV REQUIRED)

# Azure Kinect SDK
set(K4A_ROOT "C:/Program Files/Azure Kinect SDK v1.4.1")

include_directories(
    ${OpenCV_INCLUDE_DIRS}
    "${K4A_ROOT}/sdk/include"
)

link_directories(
    "${K4A_ROOT}/sdk/windows-desktop/amd64/release/lib"
)

add_executable(BatVision main.cpp)

target_link_libraries(BatVision
    ${OpenCV_LIBS}
    k4a.lib
)