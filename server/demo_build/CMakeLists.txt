cmake_minimum_required(VERSION 3.10)
project(PiPlayNowDemo)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find dependencies for Windows
if(WIN32)
    # Match the main server CMakeLists.txt approach
    set(NVIDIA_VIDEO_CODEC_SDK_PATH "${CMAKE_SOURCE_DIR}/../external/nvidia_video_codec_sdk" CACHE PATH "Path to NVIDIA Video Codec SDK")
    message(STATUS "Using SDK path: ${NVIDIA_VIDEO_CODEC_SDK_PATH}")
    
    # Get absolute path for verification
    get_filename_component(NVENC_ABSOLUTE_PATH "${NVIDIA_VIDEO_CODEC_SDK_PATH}" ABSOLUTE)
    message(STATUS "Absolute SDK path: ${NVENC_ABSOLUTE_PATH}")
    
    # Include NVENC headers 
    set(NVENC_INCLUDE_DIR "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Interface" CACHE PATH "Path to NVENC header files")
    include_directories(${NVENC_INCLUDE_DIR})
    
    # Copy the header locally for reliable access
    configure_file(
        "${NVENC_INCLUDE_DIR}/nvEncodeAPI.h"
        "${CMAKE_CURRENT_BINARY_DIR}/nvEncodeAPI.h"
        COPYONLY
    )
    include_directories(${CMAKE_CURRENT_BINARY_DIR})
    
    # CUDA Toolkit - Adjust this path to match your CUDA installation
    set(CUDA_PATH "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.9" CACHE PATH "Path to CUDA Toolkit")
    include_directories("${CUDA_PATH}/include")
    link_directories("${CUDA_PATH}/lib/x64")
    
    # DirectX - use direct linking instead of find_package
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/um")
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/shared")
    link_directories("C:/Program Files (x86)/Windows Kits/10/Lib/10.0.22621.0/um/x64")
    
    # Add include directory for the server folder to find headers
    include_directories("${CMAKE_CURRENT_SOURCE_DIR}/..")
    
    # Get absolute path to demo.cpp for clarity
    get_filename_component(DEMO_CPP_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../demo.cpp" ABSOLUTE)
    message(STATUS "Using demo.cpp at: ${DEMO_CPP_PATH}")
    
    # Demo executable - point to the source file in the server directory
    add_executable(demo 
        ${DEMO_CPP_PATH}
    )
    
    # Link libraries
    target_link_libraries(demo
        d3d11.lib
        dxgi.lib
        ws2_32.lib
        userenv.lib
        # CUDA libraries
        cuda.lib
        cudart.lib
        # NVENC library - using hardcoded path
        "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Lib/x64/nvencodeapi.lib"
    )
endif()
