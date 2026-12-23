add_library(snip_core STATIC Overlay.cpp SnipView.cpp Capture.cpp)
target_link_libraries(snip_core PUBLIC ink shcore)
target_include_directories(snip_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(ScreenShot WIN32 main.cpp ScreenShot.rc)
target_link_libraries(ScreenShot PRIVATE snip_core)
configure_file(../MediaPlay/LICENSE-Lucide.txt LICENSE-Lucide.txt COPYONLY)
add_custom_command(TARGET ScreenShot POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/LICENSE-Lucide.txt"
        "$<TARGET_FILE_DIR:ScreenShot>/LICENSE-Lucide.txt" VERBATIM)

if(BUILD_TESTING)
    add_executable(screenshot_tests tests/capture.cpp)
    target_link_libraries(screenshot_tests PRIVATE snip_core)
    add_test(NAME screenshot_tests COMMAND screenshot_tests)
    set_tests_properties(screenshot_tests PROPERTIES TIMEOUT 20)
endif()
