cmake_minimum_required(VERSION 3.16)

project(NetworkMonitor VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Network)

set(PROJECT_SOURCES
        main.cpp
        mainwindow.cpp
        mainwindow.h
        mainwindow.ui
        addipdialog.h
        addipdialog.cpp
        addipdialog.ui
        monitortype.h
        monitorworker.h
        monitorworker.cpp
        heartbeatwidget.h
        heartbeatwidget.cpp
        historywindow.h
        historywindow.cpp
        reportswindow.h
        reportswindow.cpp
        remoteapiserver.h
        remoteapiserver.cpp
        remoteaccesswindow.h
        remoteaccesswindow.cpp
        firebasepublisher.h
        firebasepublisher.cpp
        firebasesettingsdialog.h
        firebasesettingsdialog.cpp
        branchstatuschartwidget.h
        branchstatuschartwidget.cpp
        xlsxwriter.h
        xlsxwriter.cpp
        chrometabbar.h
        chrometabbar.cpp
        theme.h
        theme.cpp
        statuspilldelegate.h
        statuspilldelegate.cpp
        resources.qrc
        appicon.rc
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(NetworkMonitor
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
# Define target properties for Android with Qt 6 as:
#    set_property(TARGET NetworkMonitor APPEND PROPERTY QT_ANDROID_PACKAGE_SOURCE_DIR
#                 ${CMAKE_CURRENT_SOURCE_DIR}/android)
# For more information, see https://doc.qt.io/qt-6/qt-add-executable.html#target-creation
else()
    if(ANDROID)
        add_library(NetworkMonitor SHARED
            ${PROJECT_SOURCES}
        )
# Define properties for Android with Qt 5 after find_package() calls as:
#    set(ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
    else()
        add_executable(NetworkMonitor
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_link_libraries(NetworkMonitor PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Network)

# --- Firebase Realtime Database publishing --------------------------------
# firebasepublisher.cpp talks to the RTDB REST API over Qt Network (already
# linked above) - no Firebase C++ SDK and no extra build flags are needed. It
# stays dormant until enabled/configured at runtime via firebase.ini (or the
# in-app Firebase Settings dialog). See FIREBASE_SETUP.md.

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.NetworkMonitor)
endif()
set_target_properties(NetworkMonitor PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS NetworkMonitor
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(NetworkMonitor)
endif()
