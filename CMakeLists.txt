cmake_minimum_required(VERSION 3.10)
project(piStreamX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find packages
find_package(CUDA QUIET)

# Set SDK paths (adjust these paths to match your installation)
set(NVIDIA_VIDEO_CODEC_SDK_DIR "${CMAKE_SOURCE_DIR}/external/nvidia_video_codec_sdk")
# Set this to your actual CUDA installation path
set(CUDA_TOOLKIT_ROOT_DIR "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.0")

# Add include directories
include_directories(
    ${NVIDIA_VIDEO_CODEC_SDK_DIR}/Interface
)

if(CUDA_FOUND)
    include_directories(${CUDA_INCLUDE_DIRS})
    message(STATUS "CUDA found: ${CUDA_INCLUDE_DIRS}")
else()
    include_directories(${CUDA_TOOLKIT_ROOT_DIR}/include)
    message(STATUS "Using manual CUDA path: ${CUDA_TOOLKIT_ROOT_DIR}/include")
endif()

# Server executable
add_executable(piStreamXServer 
    server/main.cpp
)

# Set Windows-specific options
if(WIN32)
    # Include Windows SDK
    target_include_directories(piStreamXServer PRIVATE 
        "C:/Program Files (x86)/Windows Kits/10/Include/10.0.19041.0/um"
        "C:/Program Files (x86)/Windows Kits/10/Include/10.0.19041.0/shared"
    )
    
    # Add libraries
    target_link_libraries(piStreamXServer 
        d3d11.lib
        dxgi.lib
    )
    
    # Add CUDA libraries if available
    if(CUDA_FOUND)
        target_link_libraries(piStreamXServer ${CUDA_LIBRARIES})
    else()
        target_link_libraries(piStreamXServer 
            "${CUDA_TOOLKIT_ROOT_DIR}/lib/x64/cuda.lib"
            "${CUDA_TOOLKIT_ROOT_DIR}/lib/x64/cudart.lib"
        )
    endif()
endif()

# Client executable (when cross-compiling for Raspberry Pi)
if(RASPBERRY_PI)
    add_executable(piStreamXClient
        client/main.cpp
        client/decoder.cpp
    )
    
    # Find SDL2 for Raspberry Pi
    find_package(SDL2 REQUIRED)
    include_directories(${SDL2_INCLUDE_DIRS})
    
    # Link libraries
    target_link_libraries(piStreamXClient
        ${SDL2_LIBRARIES}
        # Add FFmpeg libraries here
    )
endif()
