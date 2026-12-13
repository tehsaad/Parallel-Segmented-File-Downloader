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

    # Parallel segmented download (uses threads).
    if(EXISTS "${CMAKE_SOURCE_DIR}/src/network/MultipartDownloader.cpp")
        find_package(Threads REQUIRED)
        add_executable(test_multipart
            tests/test_multipart.cpp
            src/network/MultipartDownloader.cpp
            src/network/Downloader.cpp
        )
        target_link_libraries(test_multipart PRIVATE CURL::libcurl Threads::Threads)
        pdm_warnings(test_multipart)
    endif()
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
        src/files/Database.cpp
    )
    target_link_libraries(PersonalDownloadManager PRIVATE CURL::libcurl SQLite::SQLite3)
    pdm_warnings(PersonalDownloadManager)
endif()

# --- Core unit tests: DownloadTask, DownloadQueue, FileNamer (both) -----------
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_core.cpp"
   AND EXISTS "${CMAKE_SOURCE_DIR}/src/core/DownloadTask.h")
    add_executable(test_core
        tests/test_core.cpp
        src/files/FileManager.cpp
    )
    pdm_warnings(test_core)
endif()

# --- Proposed app: the Qt Widgets GUI (both) ---------------------------------
# Built only when Qt 6 is available, so the console program still builds on a
# machine without Qt. Linux: sudo apt install qt6-base-dev
if(EXISTS "${CMAKE_SOURCE_DIR}/src/gui_main.cpp")
    find_package(Qt6 COMPONENTS Widgets QUIET)
    if(Qt6_FOUND)
        find_package(Threads REQUIRED)
        add_executable(PersonalDownloadManagerGUI
            src/gui_main.cpp
            src/ui/MainWindow.cpp
            src/ui/MainWindow.h
            src/ui/DownloadWorker.cpp
            src/ui/DownloadWorker.h
            src/ui/TaskTableModel.cpp
            src/ui/TaskTableModel.h
            src/ui/TableDelegates.cpp
            src/ui/TableDelegates.h
            src/ui/Theme.h
            src/network/Downloader.cpp
            src/network/MultipartDownloader.cpp
            src/files/FileManager.cpp
            src/files/Database.cpp
        )
        set_target_properties(PersonalDownloadManagerGUI PROPERTIES AUTOMOC ON)
        target_link_libraries(PersonalDownloadManagerGUI
            PRIVATE Qt6::Widgets CURL::libcurl SQLite::SQLite3 Threads::Threads)
        pdm_warnings(PersonalDownloadManagerGUI)
    else()
        message(STATUS "Qt6 not found - skipping the GUI (console build still works)")
    endif()
endif()
