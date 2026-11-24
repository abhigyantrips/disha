cmake_minimum_required(VERSION 3.21)

project(Disha VERSION 0.1.0 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS DBus Network NetworkAuth Quick QuickControls2 Widgets)
find_package(KF6StatusNotifierItem 6.14 REQUIRED)
find_package(KF6Wallet 6.14 REQUIRED)
find_package(LayerShellQt 6.6 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PipeWire REQUIRED IMPORTED_TARGET libpipewire-0.3)

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(disha
    src/main.cpp
    src/dashboard.cpp
    src/dashboard.h
    src/googlecalendar.cpp
    src/googlecalendar.h
    src/ticktick.cpp
    src/ticktick.h
    src/playbackcapture.cpp
    src/playbackcapture.h
    src/playbackspectrum.cpp
    src/playbackspectrum.h
    src/spectrumanalysis.cpp
    src/spectrumanalysis.h
)

qt_add_qml_module(disha
    URI Disha
    QML_FILES Dashboard.qml TaskPane.qml CalendarPane.qml
    RESOURCES assets/fonts/ZenDots-Regular.ttf
)

target_include_directories(disha PRIVATE src)
target_compile_features(disha PRIVATE cxx_std_20)
target_link_libraries(disha PRIVATE
    Qt6::DBus
    Qt6::Network
    Qt6::NetworkAuth
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Widgets
    KF6::StatusNotifierItem
    KF6::Wallet
    LayerShellQt::Interface
    PkgConfig::PipeWire
)

include(GNUInstallDirs)
install(TARGETS disha RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES assets/fonts/OFL-ZenDots.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/disha)
