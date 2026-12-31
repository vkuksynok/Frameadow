cmake_minimum_required(VERSION 3.21)
project(Frameadow VERSION 1.1.0 LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "Frameadow relies on Windows APIs and only builds on Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(QT_NO_PRIVATE_MODULE_WARNING ON) # window margins are only available through the platform interface
find_package(Qt6 6.9 REQUIRED COMPONENTS
    Core Concurrent Gui GuiPrivate LinguistTools Multimedia PrintSupport Qml Quick QuickControls2 Sql Svg Widgets)
qt_standard_project_setup(REQUIRES 6.9)

# --- Library with all of the code, shared by the application and the tests --------------------

file(GLOB_RECURSE sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM sources "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
file(GLOB_RECURSE qml_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" qml/*.qml)
foreach(file IN LISTS qml_files)
    # A flat module lets every file find its siblings wherever they are stored.
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
set_source_files_properties(qml/components/Theme.qml qml/components/Words.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_library(photos STATIC)
qt_add_qml_module(photos
    URI Frameadow
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Frameadow"
    SOURCES ${sources}
    QML_FILES ${qml_files}
)
target_include_directories(photos PUBLIC
    src src/app src/core src/edit src/library src/platform src/viewer)
target_compile_definitions(photos PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(photos
    PUBLIC
        Qt6::Concurrent Qt6::Gui Qt6::Multimedia Qt6::PrintSupport Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Sql
        Qt6::Svg Qt6::Widgets
    PRIVATE
        Qt6::GuiPrivate dxgi ole32 propsys shell32 user32 windowsapp windowscodecs
)
# Nearly all of the build time goes into parsing Qt headers.
target_precompile_headers(photos PRIVATE
    <algorithm> <cmath> <functional> <memory> <vector>
    <QtConcurrent/QtConcurrent> <QtCore/QtCore> <QtGui/QtGui> <QtQml/QtQml> <QtQml/qqmlprivate.h>
    <QtQuick/QtQuick> <QtSql/QtSql>)
# WinRT headers have to precede those of Qt here.
set_source_files_properties(src/platform/Shell.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

if(MSVC)
    target_compile_options(photos PUBLIC /utf-8 /W4 /permissive- /Zc:__cplusplus
        /wd4702) # "unreachable code" inside Qt headers
endif()

# --- Application -----------------------------------------------------------------------------

qt_add_executable(Frameadow WIN32 src/main.cpp resources/app.rc)
target_compile_definitions(Frameadow PRIVATE APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(Frameadow PRIVATE photos photosplugin)
qt_add_resources(Frameadow app_resources PREFIX / FILES resources/app.ico)

qt_add_translations(TARGETS photos
    SOURCE_TARGETS photos Frameadow
    TS_FILES i18n/Frameadow_de.ts i18n/Frameadow_en.ts i18n/Frameadow_es.ts i18n/Frameadow_fr.ts
        i18n/Frameadow_ja.ts i18n/Frameadow_pt.ts i18n/Frameadow_uk.ts
    PLURALS_TS_FILE i18n/Frameadow_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none
)

# --- Tests -----------------------------------------------------------------------------------

option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

# --- Installation: a self-contained folder ----------------------------------------------------

set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)
install(TARGETS Frameadow RUNTIME DESTINATION .)
install(DIRECTORY licenses DESTINATION .)
# The plugins left out are never used. Some of them bring along parts of Qt that are available under the GPL
# only: the virtual keyboard, Lottie and Quick 3D.
qt_generate_deploy_qml_app_script(TARGET Frameadow OUTPUT_SCRIPT deploy_script
    DEPLOY_TOOL_OPTIONS --no-opengl-sw --no-compiler-runtime
        --skip-plugin-types qmltooling,platforminputcontexts,vectorimageformats,generic
        --exclude-plugins qsqlibase,qsqlmimer,qsqloci,qsqlodbc,qsqlpsql
    NO_UNSUPPORTED_PLATFORM_ERROR)
# Qt lists the QML modules to deploy again only when QML files of the executable itself change, but
# they are all in the library. Without this a newly imported module would be missing in the folder.
function(rescan_imports_with files)
    if(TARGET Frameadow_qmlimportscan)
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/.qt/qml_imports/Frameadow_build.cmake"
            APPEND DEPENDS ${files})
    endif()
endfunction()
list(TRANSFORM qml_files PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" OUTPUT_VARIABLE scanned_files)
cmake_language(DEFER CALL rescan_imports_with "${scanned_files}") # Qt adds the command at the very end, too
# The deployment script runs at install time, so a normal variable would not reach it.
install(CODE "set(QT_DEPLOY_BIN_DIR .)")
install(SCRIPT ${deploy_script})
