cmake_minimum_required(VERSION 3.10)
project(PiPlayNow)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find dependencies for Linux
if(UNIX AND NOT APPLE)
    # Find SDL2
    find_package(SDL2 REQUIRED)
    include_directories(${SDL2_INCLUDE_DIRS})
    
    # Find FFmpeg (for a real implementation)
    # find_package(FFmpeg REQUIRED)
    # include_directories(${FFMPEG_INCLUDE_DIRS})
    
    # Client executable
    add_executable(piplaynow_client 
        main.cpp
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

# Create logs directory
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/logs)
