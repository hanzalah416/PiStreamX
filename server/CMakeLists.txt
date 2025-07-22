cmake_minimum_required(VERSION 3.10)
project(PiPlayNow)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find dependencies for Windows
if(WIN32)
    # NVIDIA Video Codec SDK - Path relative to server directory
    set(NVIDIA_VIDEO_CODEC_SDK_PATH "${CMAKE_SOURCE_DIR}/external/nvidia_video_codec_sdk" CACHE PATH "Path to NVIDIA Video Codec SDK")
    include_directories(${NVIDIA_VIDEO_CODEC_SDK_PATH}/Interface)
    
    # Also add this path to make header files accessible
    set(NVENC_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/nvidia_video_codec_sdk/Interface" CACHE PATH "Path to NVENC header files")
    include_directories(${NVENC_INCLUDE_DIR})
    
    # CUDA Toolkit - Adjust this path to match your CUDA installation
    set(CUDA_PATH "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.9" CACHE PATH "Path to CUDA Toolkit")
    include_directories("${CUDA_PATH}/include")
    link_directories("${CUDA_PATH}/lib/x64")
    
    # DirectX - use direct linking instead of find_package
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/um")
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/shared")
    link_directories("C:/Program Files (x86)/Windows Kits/10/Lib/10.0.22621.0/um/x64")
    
    # Server executable
    add_executable(piplaynow_server 
        main.cpp
    )
    
    # Link libraries
    target_link_libraries(piplaynow_server
        d3d11.lib
        dxgi.lib
        ws2_32.lib
        userenv.lib
        # CUDA libraries
        cuda.lib
        cudart.lib
        # NVIDIA Video Codec SDK library - corrected path
        "${CMAKE_SOURCE_DIR}/external/nvidia_video_codec_sdk/Lib/x64/nvencodeapi.lib"
    )
    
    # Define preprocessor macros
    target_compile_definitions(piplaynow_server PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX  # Prevent Windows from defining min/max macros
        _CRT_SECURE_NO_WARNINGS  # Disable warnings about unsafe functions
    )
endif()

# Install target
install(TARGETS piplaynow_server DESTINATION bin)

# Create logs directory
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/logs)
