if(APPLE)
    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        pastes_add_contract(macos_signing_contract headless ${Python3_EXECUTABLE}
            -B ${CMAKE_CURRENT_SOURCE_DIR}/macos_signing_test.py)
    endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(TARGET fcitxplatforminputcontextplugin-qt6)
        add_executable(fcitx_plugin_test fcitx_plugin_test.cpp)
        target_link_libraries(fcitx_plugin_test PRIVATE Qt6::Core)
        add_dependencies(fcitx_plugin_test fcitxplatforminputcontextplugin-qt6)
        pastes_add_contract(fcitx_plugin_contract headless fcitx_plugin_test
            $<TARGET_FILE:fcitxplatforminputcontextplugin-qt6>)
    endif()
    pastes_add_contract(linux_packaging_contract headless
        ${CMAKE_COMMAND} -DPASTES_SOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DPASTES_TEST_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/linux_packaging_test.cmake)
endif()
