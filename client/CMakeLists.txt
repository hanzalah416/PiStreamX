cmake_minimum_required(VERSION 3.10)
project(PiPlayNow)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find dependencies for Windows
if(WIN32)
    # NVIDIA Video Codec SDK - Path relative to client directory
    set(NVIDIA_VIDEO_CODEC_SDK_PATH "${CMAKE_SOURCE_DIR}/../external/nvidia_video_codec_sdk" CACHE PATH "Path to NVIDIA Video Codec SDK")
    include_directories(${NVIDIA_VIDEO_CODEC_SDK_PATH}/Interface)
    
    # CUDA Toolkit - Adjust this path to match your CUDA installation
    set(CUDA_PATH "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v12.9" CACHE PATH "Path to CUDA Toolkit")
    include_directories("${CUDA_PATH}/include")
    link_directories("${CUDA_PATH}/lib/x64")
    
    # DirectX - use direct linking instead of find_package
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/um")
    include_directories("C:/Program Files (x86)/Windows Kits/10/Include/10.0.22621.0/shared")
    link_directories("C:/Program Files (x86)/Windows Kits/10/Lib/10.0.22621.0/um/x64")
    
    # Client executable
    add_executable(piplaynow_client 
        main.cpp
    )
    
    # Link libraries
    target_link_libraries(piplaynow_client
        d3d11.lib
        dxgi.lib
        ws2_32.lib
        userenv.lib
        # NVIDIA Video Codec SDK libraries
        "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Lib/x64/nvcuvid.lib"
        "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Lib/x64/nvencodeapi.lib"
    )
    
    # Define preprocessor macros
    target_compile_definitions(piplaynow_client PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX  # Prevent Windows from defining min/max macros
        _CRT_SECURE_NO_WARNINGS  # Disable warnings about unsafe functions
        DEBUG_NETWORK  # Enable network debugging
    )
    
    # Create a debug version with additional debugging info
    add_executable(piplaynow_client_debug 
        main.cpp
    )
    
    # Link libraries for debug version
    target_link_libraries(piplaynow_client_debug
        d3d11.lib
        dxgi.lib
        ws2_32.lib
        userenv.lib
        # NVIDIA Video Codec SDK libraries
        "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Lib/x64/nvcuvid.lib"
        "${NVIDIA_VIDEO_CODEC_SDK_PATH}/Lib/x64/nvencodeapi.lib"
    )
    
    # Add debug flags
    target_compile_definitions(piplaynow_client_debug PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
        DEBUG_NETWORK
        DEBUG_VERBOSE
    )
endif()

# For Linux/Raspberry Pi
if(UNIX AND NOT APPLE)
    # Find SDL2
    find_package(SDL2 REQUIRED)
    include_directories(${SDL2_INCLUDE_DIRS})
    
    # Find FFmpeg (for a real implementation)
    # find_package(FFmpeg REQUIRED)
    # include_directories(${FFMPEG_INCLUDE_DIRS})
    
    # Client executable for Linux
    add_executable(piplaynow_client 
        main.cpp
        decoder.cpp
    )
    
    # Link libraries
    target_link_libraries(piplaynow_client
        ${SDL2_LIBRARIES}
        # ${FFMPEG_LIBRARIES}
        pthread
    )
endif()

# Install target
install(TARGETS piplaynow_client DESTINATION bin)

# Create logs directory in build folder
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/logs)
