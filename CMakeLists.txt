cmake_minimum_required(VERSION 3.16)

project(PersonalDownloadManager
    VERSION 1.1
    DESCRIPTION "Parallel Segmented File Downloader"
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

if(WIN32)
    # windows.h without its min/max macros (they break std::min / std::max).
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
    # The sources are UTF-8 (they contain characters such as "…" and "✓").
    add_compile_options(/utf-8)
endif()
# Windows programs read file names as UTF-8 (see packaging/windows/app.manifest).
function(pdm_windows_manifest target)
    if(WIN32 AND MSVC)
        target_sources(${target} PRIVATE "${CMAKE_SOURCE_DIR}/packaging/windows/app.manifest")
    endif()
endfunction()

find_package(Threads REQUIRED)

# --- Shared core: retry rules, speed limit, SHA-256, schedule, segment plan,
#     URL helpers and the HLS / DASH readers. Plain C++, no libraries needed.
file(GLOB PSFD_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/core/*.cpp" "${CMAKE_SOURCE_DIR}/src/media/*.cpp")
add_library(psfd_core STATIC ${PSFD_CORE_SOURCES})
target_include_directories(psfd_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(psfd_core PUBLIC Threads::Threads)
pdm_warnings(psfd_core)

# --- Part A: Networking (Saad) -----------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/network/Downloader.cpp")
    # Linux: sudo apt install libcurl4-openssl-dev
    # Windows: vcpkg install curl, then pass the vcpkg toolchain file to cmake
    find_package(CURL REQUIRED)
    file(GLOB PSFD_NET_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/network/*.cpp")
    add_library(psfd_net STATIC ${PSFD_NET_SOURCES})
    target_link_libraries(psfd_net PUBLIC psfd_core CURL::libcurl Threads::Threads)
    pdm_warnings(psfd_net)

    add_executable(test_network tests/test_network.cpp)
    target_link_libraries(test_network PRIVATE psfd_net)
    pdm_warnings(test_network)

    add_executable(test_multipart tests/test_multipart.cpp)
    target_link_libraries(test_multipart PRIVATE psfd_net)
    pdm_warnings(test_multipart)
endif()

# --- Part B: File handling (Umais) -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/files/FileManager.cpp")
    # Linux: sudo apt install libsqlite3-dev
    # Windows: vcpkg install sqlite3, then pass the vcpkg toolchain file to cmake
    find_package(SQLite3 REQUIRED)
    add_library(psfd_files STATIC src/files/FileManager.cpp src/files/Database.cpp)
    target_link_libraries(psfd_files PUBLIC psfd_core SQLite::SQLite3)
    pdm_warnings(psfd_files)

    add_executable(test_files tests/test_files.cpp)
    target_link_libraries(test_files PRIVATE psfd_files)
    pdm_warnings(test_files)
endif()

# --- Integration: the real program -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/main.cpp" AND TARGET psfd_net AND TARGET psfd_files)
    add_executable(PersonalDownloadManager src/main.cpp)
    pdm_windows_manifest(PersonalDownloadManager)
    target_link_libraries(PersonalDownloadManager PRIVATE psfd_net psfd_files)
    pdm_warnings(PersonalDownloadManager)
endif()

# --- Unit tests that need no network -----------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_core.cpp" AND TARGET psfd_files)
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE psfd_files)
    pdm_warnings(test_core)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_engine.cpp" AND TARGET psfd_files)
    add_executable(test_engine tests/test_engine.cpp)
    target_link_libraries(test_engine PRIVATE psfd_files)
    pdm_warnings(test_engine)
endif()
# Against a local test server (tests/server.py), no internet needed.
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_local.cpp" AND TARGET psfd_net AND TARGET psfd_files)
    add_executable(test_local tests/test_local.cpp)
    target_link_libraries(test_local PRIVATE psfd_net psfd_files)
    pdm_warnings(test_local)
endif()

# --- Proposed app: the Qt Widgets GUI (both) ---------------------------------
# Built only when Qt 6 is available, so the console program still builds on a
# machine without Qt. Linux: sudo apt install qt6-base-dev
if(EXISTS "${CMAKE_SOURCE_DIR}/src/gui_main.cpp")
    find_package(Qt6 COMPONENTS Widgets Network QUIET)
    if(Qt6_FOUND)
        find_package(Threads REQUIRED)

        # The browser helper and the system registration (Qt Core + Network only).
        add_library(psfd_host STATIC
            src/host/Ipc.cpp src/host/Ipc.h
            src/host/NativeHost.cpp src/host/NativeHost.h
            src/host/SystemIntegration.cpp src/host/SystemIntegration.h)
        target_include_directories(psfd_host PUBLIC src)
        target_link_libraries(psfd_host PUBLIC Qt6::Core Qt6::Network psfd_net)
        pdm_warnings(psfd_host)

        # psfd-native-host: the small console program the browser starts.
        add_executable(psfd-native-host src/host/host_main.cpp)
        target_link_libraries(psfd-native-host PRIVATE psfd_host)
        pdm_warnings(psfd-native-host)
        pdm_windows_manifest(psfd-native-host)

        add_executable(PersonalDownloadManagerGUI
            src/gui_main.cpp
            src/ui/AddDialog.cpp
            src/ui/AddDialog.h
            src/ui/Background.cpp
            src/ui/Background.h
            src/ui/MainWindow.cpp
            src/ui/MainWindowJobs.cpp
            src/ui/MainWindow.h
            src/ui/DownloadWorker.cpp
            src/ui/DownloadWorker.h
            src/ui/TaskTableModel.cpp
            src/ui/TaskTableModel.h
            src/ui/Pages.cpp
            src/ui/Pages.h
            src/ui/Widgets.cpp
            src/ui/Widgets.h
            src/ui/Settings.h
            src/ui/icons.qrc
            src/ui/Theme.h
        )
        set_target_properties(PersonalDownloadManagerGUI PROPERTIES AUTOMOC ON AUTORCC ON)
        if(WIN32)
            # The .exe gets the logo icon and opens without a black console window.
            target_sources(PersonalDownloadManagerGUI PRIVATE packaging/windows/app.rc)
            set_target_properties(PersonalDownloadManagerGUI PROPERTIES WIN32_EXECUTABLE ON)
        endif()
        target_link_libraries(PersonalDownloadManagerGUI
            PRIVATE Qt6::Widgets Qt6::Network psfd_host psfd_net psfd_files)
        pdm_warnings(PersonalDownloadManagerGUI)
        pdm_windows_manifest(PersonalDownloadManagerGUI)
    else()
        message(STATUS "Qt6 not found - skipping the GUI (console build still works)")
    endif()
endif()

# =============================================================================
# Installing and packaging (.deb on Linux, .exe installer / .zip on Windows)
# =============================================================================
# install() says WHICH files go WHERE when the app is installed.
# CPack then wraps those files into one package file:
#   Linux:   cmake --build build && cd build && cpack -G DEB
#   Windows: cmake --build build --config Release && cd build && cpack -G NSIS -C Release
if(TARGET PersonalDownloadManagerGUI)
    include(GNUInstallDirs)

    # The program itself: /usr/bin on Linux, <install folder>\bin on Windows.
    install(TARGETS PersonalDownloadManagerGUI psfd-native-host RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(TARGET PersonalDownloadManager)  # the console version
        install(TARGETS PersonalDownloadManager RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()

    if(WIN32)
        if(CMAKE_VERSION VERSION_LESS 3.21)
            message(FATAL_ERROR "Packaging on Windows needs CMake 3.21 or newer")
        endif()
        # Windows has no package manager, so the installer must carry every DLL:
        #  * libcurl, SQLite (and what they need) from vcpkg
        #    vcpkg copies them next to the built .exe (libcurl.dll, libz.dll,
        #    sqlite3.dll), so install every DLL found there. (TARGET_RUNTIME_DLLS
        #    alone missed them: CMake does not know SQLite/zlib are DLLs.)
        install(CODE "
            file(GLOB pdm_dlls \"$<TARGET_FILE_DIR:PersonalDownloadManagerGUI>/*.dll\")
            file(INSTALL \${pdm_dlls}
                 DESTINATION \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
        ")
        #  * Qt's DLLs and plugins, copied by Qt's own deploy tool (windeployqt)
        qt_generate_deploy_app_script(TARGET PersonalDownloadManagerGUI
            OUTPUT_SCRIPT pdm_deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
        install(SCRIPT ${pdm_deploy_script})
        #  * qt.conf next to the .exe: tells Qt its plugins (qwindows.dll ...)
        #    are in <install folder>\plugins, not beside the .exe.
        install(CODE "
            file(WRITE \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/qt.conf\"
                 \"[Paths]\\nPrefix = ..\\nPlugins = plugins\\n\")
        ")
        # The title font, next to the .exe (Theme.h looks in <exe folder>/assets/fonts).
        install(DIRECTORY assets/fonts DESTINATION ${CMAKE_INSTALL_BINDIR}/assets)
        # The browser extension, for "Load unpacked" (the app copies it to %LOCALAPPDATA%).
        install(DIRECTORY extension DESTINATION ${CMAKE_INSTALL_BINDIR})
    else()
        # Linux: the title font, the app-menu entry and its icon.
        install(DIRECTORY assets/fonts
                DESTINATION ${CMAKE_INSTALL_DATADIR}/parallel-segmented-downloader)
        install(DIRECTORY extension
                DESTINATION ${CMAKE_INSTALL_DATADIR}/parallel-segmented-downloader)
        install(FILES packaging/linux/parallel-segmented-downloader.desktop
                DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES packaging/icon.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
                RENAME parallel-segmented-downloader.png)
    endif()

    # ---- CPack: what the package is called and what it says about itself ----
    set(CPACK_PACKAGE_NAME "parallel-segmented-downloader")
    set(CPACK_PACKAGE_VENDOR "TehSaad")
    set(CPACK_PACKAGE_CONTACT "TehSaad <tehsaad13453310@gmail.com>")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
        "Download manager that downloads files in parallel parts, with pause and resume")
    set(CPACK_PACKAGE_HOMEPAGE_URL
        "https://github.com/tehsaad/Parallel-Segmented-File-Downloader")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "Parallel Segmented File Downloader")
    # Start-menu shortcut on Windows: <exe name> <shortcut text>
    set(CPACK_PACKAGE_EXECUTABLES
        "PersonalDownloadManagerGUI" "Parallel Segmented File Downloader")

    # .deb (Linux)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)          # name_version_arch.deb
    set(CPACK_DEBIAN_PACKAGE_SECTION "net")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)           # works out the needed libraries
                                                     # (libcurl, libsqlite3, Qt 6) itself

    # .exe installer (Windows, needs the free NSIS tool) and a plain .zip
    set(CPACK_NSIS_DISPLAY_NAME "Parallel Segmented File Downloader")
    set(CPACK_NSIS_PACKAGE_NAME "Parallel Segmented File Downloader")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/packaging/windows/app.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_SOURCE_DIR}/packaging/windows/app.ico")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\PersonalDownloadManagerGUI.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)

    if(WIN32)
        set(CPACK_GENERATOR "NSIS;ZIP")
    else()
        set(CPACK_GENERATOR "DEB")
    endif()
    include(CPack)
endif()
