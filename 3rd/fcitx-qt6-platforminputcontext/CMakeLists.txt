# Qt's platform input context factory is part of the private GUI API.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6GuiPrivate QUIET CONFIG)
endif()
if(NOT TARGET Qt6::GuiPrivate)
    message(FATAL_ERROR "Bundled Fcitx needs the matching Qt GUI private headers "
        "(qt6-base-private-dev or qt6-qtbase-private-devel).")
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)

set(fcitx_sources
    fcitxinputcontextproxy.cpp fcitxqtdbustypes.cpp fcitxwatcher.cpp
    qfcitxplatforminputcontext.cpp main.cpp qtkey.cpp)
foreach(interface InputContext InputContext1 InputMethod InputMethod1)
    set(xml "org.fcitx.Fcitx.${interface}.xml")
    set_source_files_properties("${xml}" PROPERTIES INCLUDE fcitxqtdbustypes.h)
    string(TOLOWER "${interface}" proxy)
    qt6_add_dbus_interface(fcitx_sources "${xml}" "${proxy}proxy")
endforeach()

add_library(fcitxplatforminputcontextplugin-qt6 MODULE ${fcitx_sources})
set_target_properties(fcitxplatforminputcontextplugin-qt6 PROPERTIES
    CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(fcitxplatforminputcontextplugin-qt6 PRIVATE QT_NO_KEYWORDS)
target_include_directories(fcitxplatforminputcontextplugin-qt6 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(fcitxplatforminputcontextplugin-qt6 PRIVATE
    Qt6::GuiPrivate Qt6::DBus PkgConfig::XKBCOMMON)
