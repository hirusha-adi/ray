cmake_minimum_required(VERSION 3.24)
project(ray VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)
include(CTest)
option(RAY_INSTALL_LICENSE "Install the MIT license when the packager does not install its own copy" ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets DBus Concurrent Pdf Sql)
find_package(LayerShellQt 6.3 REQUIRED)
find_package(LibIcal CONFIG QUIET)
foreach(module IN ITEMS Baloo I18n IconThemes KIO GlobalAccel StatusNotifierItem WindowSystem Service Runner)
    find_package(KF6${module} 6.13 REQUIRED)
endforeach()

add_library(ray_core STATIC
    src/result.h
    src/glob.cpp
    src/filesearch.cpp
    src/fileclient.cpp
    src/desktopsearch.cpp
    src/answers.cpp
    src/actions.cpp
    src/integrations.cpp
    src/scripts.cpp
    src/scripteditor.cpp
    src/search.cpp
    src/history.cpp
    src/launcher.cpp
    src/preferences.cpp
    src/preview.cpp
    src/reminders.cpp
    src/photoaction.cpp
)
target_include_directories(ray_core PUBLIC src)
if(LayerShellQt_VERSION VERSION_LESS 6.6)
    target_compile_definitions(ray_core PRIVATE RAY_LEGACY_LAYER_SHELL)
endif()
target_link_libraries(ray_core PUBLIC
    Qt6::Widgets Qt6::DBus Qt6::Concurrent Qt6::Pdf Qt6::Sql
    LayerShellQt::Interface KF6::WindowSystem KF6::IconThemes KF6::I18n KF6::Service KF6::Runner
    KF6::Baloo KF6::KIOCore KF6::KIOGui KF6::KIOFileWidgets
)
if(TARGET icalvcard)
    target_link_libraries(ray_core PRIVATE ical icalvcard)
    target_compile_definitions(ray_core PUBLIC RAY_HAVE_LIBICAL)
elseif(TARGET ical)
    # libical 3 supports calendars but needs a separate vCard reader.
    find_package(KF6Contacts 6.13 QUIET)
    if(TARGET KF6::Contacts)
        target_link_libraries(ray_core PRIVATE ical KF6::Contacts)
        target_compile_definitions(ray_core PUBLIC RAY_HAVE_LIBICAL PRIVATE RAY_USE_KCONTACTS)
    endif()
endif()
target_compile_options(ray_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(ray src/main.cpp)
target_compile_definitions(ray PRIVATE RAY_VERSION="${PROJECT_VERSION}")
qt_add_resources(ray icons PREFIX "/" FILES resources/ray.svg)
target_link_libraries(ray PRIVATE ray_core KF6::GlobalAccel KF6::StatusNotifierItem)

install(TARGETS ray RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/io.github.hirusha_adi.ray.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/ray.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME io.github.hirusha_adi.ray.svg)
if(RAY_INSTALL_LICENSE)
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ray-launcher)
endif()

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    foreach(test IN ITEMS glob search filesearch answers desktopsearch launcher photoaction reminders history scripts)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test}_test.cpp")
            add_executable(${test}_test tests/${test}_test.cpp)
            add_dependencies(${test}_test ray)
            target_link_libraries(${test}_test PRIVATE ray_core Qt6::Test)
            target_compile_definitions(${test}_test PRIVATE RAY_ICON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/resources/ray.svg")
            add_test(NAME ${test} COMMAND dbus-run-session -- $<TARGET_FILE:${test}_test>)
            set_tests_properties(${test} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
        endif()
    endforeach()
endif()
