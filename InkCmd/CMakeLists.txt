enable_language(C)
set(vterm third_party/libvterm)
add_library(cmd_vterm STATIC
    ${vterm}/src/encoding.c ${vterm}/src/keyboard.c ${vterm}/src/mouse.c
    ${vterm}/src/parser.c ${vterm}/src/pen.c ${vterm}/src/screen.c
    ${vterm}/src/state.c ${vterm}/src/unicode.c ${vterm}/src/vterm.c)
target_compile_features(cmd_vterm PRIVATE c_std_11)
target_compile_definitions(cmd_vterm PRIVATE _CRT_SECURE_NO_WARNINGS)
target_include_directories(cmd_vterm PUBLIC ${vterm}/include)

add_library(ink_cmd_core STATIC Session.cpp Terminal.cpp)
target_link_libraries(ink_cmd_core PUBLIC ink cmd_vterm)
add_executable(ink_cmd WIN32 main.cpp)
target_link_libraries(ink_cmd PRIVATE ink_cmd_core)
add_custom_command(TARGET ink_cmd POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/${vterm}/LICENSE" "$<TARGET_FILE_DIR:ink_cmd>/libvterm-LICENSE.txt")
if(BUILD_TESTING)
    add_executable(ink_cmd_tests tests.cpp)
    target_link_libraries(ink_cmd_tests PRIVATE ink_cmd_core)
    add_test(NAME ink_cmd_tests COMMAND ink_cmd_tests)
    set_tests_properties(ink_cmd_tests PROPERTIES TIMEOUT 40)
endif()
