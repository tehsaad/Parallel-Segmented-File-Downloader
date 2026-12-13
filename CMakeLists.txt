cmake_minimum_required(VERSION 3.16)

project(PersonalDownloadManager
    VERSION 1.0
    DESCRIPTION "Personal Download Manager (console MVP)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Writes build/compile_commands.json so VS Code finds the includes
# (e.g. "common/DownloadResult.h") exactly as the compiler does.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# This same file is used on every branch. Each part is only built when its
# files exist, so the Networking and File-Handling branches build on their own.

function(pdm_warnings target)
    target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# --- Part A: Networking (Saad) -----------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/network/Downloader.cpp")
    # Linux: sudo apt install libcurl4-openssl-dev
    # Windows: vcpkg install curl, then pass the vcpkg toolchain file to cmake
    find_package(CURL REQUIRED)

    add_executable(test_network
        tests/test_network.cpp
        src/network/Downloader.cpp
    )
    target_link_libraries(test_network PRIVATE CURL::libcurl)
    pdm_warnings(test_network)
endif()

# --- Part B: File handling (Umais) -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/files/FileManager.cpp")
    # Linux: sudo apt install libsqlite3-dev
    # Windows: vcpkg install sqlite3, then pass the vcpkg toolchain file to cmake
    find_package(SQLite3 REQUIRED)

    add_executable(test_files
        tests/test_files.cpp
        src/files/FileManager.cpp
        src/files/Database.cpp
    )
    target_link_libraries(test_files PRIVATE SQLite::SQLite3)
    pdm_warnings(test_files)
endif()

# --- Integration: the real program -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/main.cpp"
   AND EXISTS "${CMAKE_SOURCE_DIR}/src/network/Downloader.cpp"
   AND EXISTS "${CMAKE_SOURCE_DIR}/src/files/FileManager.cpp")
    add_executable(PersonalDownloadManager
        src/main.cpp
        src/network/Downloader.cpp
        src/files/FileManager.cpp
    )
    target_link_libraries(PersonalDownloadManager PRIVATE CURL::libcurl)
    pdm_warnings(PersonalDownloadManager)
endif()
