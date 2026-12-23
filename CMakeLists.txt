cmake_minimum_required(VERSION 3.16)

project(PersonalDownloadManager
    VERSION 1.0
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
            src/ui/Pages.cpp
            src/ui/Pages.h
            src/ui/Widgets.cpp
            src/ui/Widgets.h
            src/ui/Settings.h
            src/ui/icons.qrc
            src/ui/Theme.h
            src/network/Downloader.cpp
            src/network/MultipartDownloader.cpp
            src/files/FileManager.cpp
            src/files/Database.cpp
        )
        set_target_properties(PersonalDownloadManagerGUI PROPERTIES AUTOMOC ON AUTORCC ON)
        if(WIN32)
            # The .exe gets the logo icon and opens without a black console window.
            target_sources(PersonalDownloadManagerGUI PRIVATE packaging/windows/app.rc)
            set_target_properties(PersonalDownloadManagerGUI PROPERTIES WIN32_EXECUTABLE ON)
        endif()
        target_link_libraries(PersonalDownloadManagerGUI
            PRIVATE Qt6::Widgets CURL::libcurl SQLite::SQLite3 Threads::Threads)
        pdm_warnings(PersonalDownloadManagerGUI)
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
    install(TARGETS PersonalDownloadManagerGUI RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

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
    else()
        # Linux: the title font, the app-menu entry and its icon.
        install(DIRECTORY assets/fonts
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
