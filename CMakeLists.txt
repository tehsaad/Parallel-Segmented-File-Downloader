cmake_minimum_required(VERSION 3.16)

project(Fetchly
    VERSION 1.2
    DESCRIPTION "Fetchly: a download manager with parallel parts, pause and resume"
    LANGUAGES CXX
)

# The version, for the code (window, browser helper, user agent).
add_compile_definitions(FETCHLY_VERSION="${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Writes build/compile_commands.json so VS Code finds the includes
# (e.g. "common/DownloadResult.h") exactly as the compiler does.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# This same file is used on every branch. Each part is only built when its
# files exist, so the Networking and File-Handling branches build on their own.

function(fetchly_warnings target)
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
function(fetchly_windows_manifest target)
    if(WIN32 AND MSVC)
        target_sources(${target} PRIVATE "${CMAKE_SOURCE_DIR}/packaging/windows/app.manifest")
    endif()
endfunction()

# Windows programs: name, version and copyright in Properties -> Details.
# Code signing (SignPath) needs these too.
function(fetchly_windows_version target description)
    if(WIN32)
        set(FETCHLY_RC_NAME "${target}")
        set(FETCHLY_RC_DESCRIPTION "${description}")
        if(PROJECT_VERSION_PATCH)
            set(FETCHLY_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
        else()
            set(FETCHLY_VERSION_PATCH 0)
        endif()
        configure_file("${CMAKE_SOURCE_DIR}/packaging/windows/version.rc.in"
                       "${CMAKE_BINARY_DIR}/version-${target}.rc" @ONLY)
        target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/version-${target}.rc")
    endif()
endfunction()

find_package(Threads REQUIRED)

# --- Shared core: retry rules, speed limit, SHA-256, schedule, segment plan,
#     URL helpers and the HLS / DASH readers. Plain C++, no libraries needed.
file(GLOB FETCHLY_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/core/*.cpp" "${CMAKE_SOURCE_DIR}/src/media/*.cpp")
add_library(fetchly_core STATIC ${FETCHLY_CORE_SOURCES})
target_include_directories(fetchly_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(fetchly_core PUBLIC Threads::Threads)
fetchly_warnings(fetchly_core)

# --- Part A: Networking (Saad) -----------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/network/Downloader.cpp")
    # Linux: sudo apt install libcurl4-openssl-dev
    # Windows: vcpkg install curl, then pass the vcpkg toolchain file to cmake
    find_package(CURL REQUIRED)
    file(GLOB FETCHLY_NET_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/network/*.cpp")
    add_library(fetchly_net STATIC ${FETCHLY_NET_SOURCES})
    target_link_libraries(fetchly_net PUBLIC fetchly_core CURL::libcurl Threads::Threads)
    fetchly_warnings(fetchly_net)

    add_executable(test_network tests/test_network.cpp)
    target_link_libraries(test_network PRIVATE fetchly_net)
    fetchly_warnings(test_network)

    add_executable(test_multipart tests/test_multipart.cpp)
    target_link_libraries(test_multipart PRIVATE fetchly_net)
    fetchly_warnings(test_multipart)
endif()

# --- Part B: File handling (Umais) -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/files/FileManager.cpp")
    # Linux: sudo apt install libsqlite3-dev
    # Windows: vcpkg install sqlite3, then pass the vcpkg toolchain file to cmake
    find_package(SQLite3 REQUIRED)
    add_library(fetchly_files STATIC src/files/FileManager.cpp src/files/Database.cpp)
    target_link_libraries(fetchly_files PUBLIC fetchly_core SQLite::SQLite3)
    fetchly_warnings(fetchly_files)

    add_executable(test_files tests/test_files.cpp)
    target_link_libraries(test_files PRIVATE fetchly_files)
    fetchly_warnings(test_files)
endif()

# --- Integration: the real program -------------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/main.cpp" AND TARGET fetchly_net AND TARGET fetchly_files)
    add_executable(fetchly-cli src/main.cpp)
    fetchly_windows_manifest(fetchly-cli)
    fetchly_windows_version(fetchly-cli "Fetchly console download manager")
    target_link_libraries(fetchly-cli PRIVATE fetchly_net fetchly_files)
    fetchly_warnings(fetchly-cli)
endif()

# --- Unit tests that need no network -----------------------------------------
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_core.cpp" AND TARGET fetchly_files)
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE fetchly_files)
    fetchly_warnings(test_core)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_engine.cpp" AND TARGET fetchly_files)
    add_executable(test_engine tests/test_engine.cpp)
    target_link_libraries(test_engine PRIVATE fetchly_files)
    fetchly_warnings(test_engine)
endif()
# Against a local test server (tests/server.py), no internet needed.
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/test_local.cpp" AND TARGET fetchly_net AND TARGET fetchly_files)
    add_executable(test_local tests/test_local.cpp)
    target_link_libraries(test_local PRIVATE fetchly_net fetchly_files)
    fetchly_warnings(test_local)
endif()

# --- Proposed app: the Qt Widgets GUI (both) ---------------------------------
# Built only when Qt 6 is available, so the console program still builds on a
# machine without Qt. Linux: sudo apt install qt6-base-dev
if(EXISTS "${CMAKE_SOURCE_DIR}/src/gui_main.cpp")
    find_package(Qt6 COMPONENTS Widgets Network QUIET)
    if(Qt6_FOUND)
        find_package(Threads REQUIRED)

        # The browser helper and the system registration (Qt Core + Network only).
        add_library(fetchly_host STATIC
            src/host/Ipc.cpp src/host/Ipc.h
            src/host/NativeHost.cpp src/host/NativeHost.h
            src/host/SystemIntegration.cpp src/host/SystemIntegration.h)
        target_include_directories(fetchly_host PUBLIC src)
        target_link_libraries(fetchly_host PUBLIC Qt6::Core Qt6::Network fetchly_net)
        fetchly_warnings(fetchly_host)

        # fetchly-native-host: the small console program the browser starts.
        add_executable(fetchly-native-host src/host/host_main.cpp)
        target_link_libraries(fetchly-native-host PRIVATE fetchly_host)
        fetchly_warnings(fetchly-native-host)
        fetchly_windows_manifest(fetchly-native-host)
        fetchly_windows_version(fetchly-native-host "Fetchly browser helper")

        add_executable(fetchly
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
        set_target_properties(fetchly PROPERTIES AUTOMOC ON AUTORCC ON)
        if(WIN32)
            # The .exe gets the logo icon and opens without a black console window.
            target_sources(fetchly PRIVATE packaging/windows/app.rc)
            set_target_properties(fetchly PROPERTIES WIN32_EXECUTABLE ON)
        endif()
        target_link_libraries(fetchly
            PRIVATE Qt6::Widgets Qt6::Network fetchly_host fetchly_net fetchly_files)
        fetchly_warnings(fetchly)
        fetchly_windows_manifest(fetchly)
        fetchly_windows_version(fetchly "Fetchly download manager")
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
if(TARGET fetchly)
    include(GNUInstallDirs)

    # The program itself: /usr/bin on Linux, <install folder>\bin on Windows.
    install(TARGETS fetchly fetchly-native-host RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(TARGET fetchly-cli)  # the console version
        install(TARGETS fetchly-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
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
            file(GLOB fetchly_dlls \"$<TARGET_FILE_DIR:fetchly>/*.dll\")
            file(INSTALL \${fetchly_dlls}
                 DESTINATION \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
        ")
        #  * Qt's DLLs and plugins, copied by Qt's own deploy tool (windeployqt)
        qt_generate_deploy_app_script(TARGET fetchly
            OUTPUT_SCRIPT fetchly_deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
        install(SCRIPT ${fetchly_deploy_script})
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
        # The licence, next to the program.
        install(FILES LICENSE NOTICE DESTINATION .)
    else()
        # Linux: the title font, the app-menu entry and its icon.
        install(DIRECTORY assets/fonts
                DESTINATION ${CMAKE_INSTALL_DATADIR}/fetchly)
        install(DIRECTORY extension
                DESTINATION ${CMAKE_INSTALL_DATADIR}/fetchly)
        install(FILES packaging/linux/fetchly.desktop
                DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES packaging/icon.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
                RENAME fetchly.png)
        # Software centres (GNOME Software, Discover) read this description.
        install(FILES packaging/linux/io.github.tehsaad.fetchly.metainfo.xml
                DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
        # Manual pages: man fetchly, man fetchly-cli, man fetchly-native-host.
        install(FILES packaging/linux/fetchly.1 packaging/linux/fetchly-cli.1
                      packaging/linux/fetchly-native-host.1
                DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
    endif()

    # ---- CPack: what the package is called and what it says about itself ----
    set(CPACK_PACKAGE_NAME "fetchly")
    set(CPACK_PACKAGE_VENDOR "TehSaad")
    set(CPACK_PACKAGE_CONTACT "TehSaad <tehsaad13453310@gmail.com>")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
        "Download manager that downloads files in parallel parts, with pause and resume")
    set(CPACK_PACKAGE_HOMEPAGE_URL
        "https://github.com/tehsaad/Fetchly")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "Fetchly")
    # Start-menu shortcut on Windows: <exe name> <shortcut text>
    set(CPACK_PACKAGE_EXECUTABLES
        "fetchly" "Fetchly")

    # .deb (Linux)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)          # name_version_arch.deb
    set(CPACK_DEBIAN_PACKAGE_SECTION "net")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)           # works out the needed libraries
                                                     # (libcurl, libsqlite3, Qt 6) itself

    # .exe installer (Windows, needs the free NSIS tool) and a plain .zip
    # Licence page in the installer (NSIS wants a file name with an extension).
    configure_file("${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_BINARY_DIR}/LICENSE.txt" COPYONLY)
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_BINARY_DIR}/LICENSE.txt")
    set(CPACK_NSIS_DISPLAY_NAME "Fetchly")
    set(CPACK_NSIS_PACKAGE_NAME "Fetchly")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/packaging/windows/app.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_SOURCE_DIR}/packaging/windows/app.ico")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\fetchly.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    # Name, version and copyright in the installer's Properties -> Details
    # (code signing checks them).
    if(PROJECT_VERSION_PATCH)
        set(FETCHLY_VERSION4 "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}.0")
    else()
        set(FETCHLY_VERSION4 "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.0.0")
    endif()
    # (single quotes: CPack breaks double quotes inside this value)
    set(CPACK_NSIS_DEFINES "
  VIProductVersion '${FETCHLY_VERSION4}'
  VIFileVersion '${FETCHLY_VERSION4}'
  VIAddVersionKey /LANG=1033 'ProductName' 'Fetchly'
  VIAddVersionKey /LANG=1033 'ProductVersion' '${PROJECT_VERSION}'
  VIAddVersionKey /LANG=1033 'FileVersion' '${PROJECT_VERSION}'
  VIAddVersionKey /LANG=1033 'FileDescription' 'Fetchly installer'
  VIAddVersionKey /LANG=1033 'CompanyName' 'TehSaad'
  VIAddVersionKey /LANG=1033 'LegalCopyright' 'Copyright 2026 Saad Rizwan and Hafiz Muhammad Umais Amjad. Apache License 2.0.'")

    if(WIN32)
        set(CPACK_GENERATOR "NSIS;ZIP")
    else()
        set(CPACK_GENERATOR "DEB")
    endif()
    include(CPack)
endif()
