add_library(ink_rpa_core STATIC Rpa.cpp Workflow.cpp Desktop.cpp)
target_link_libraries(ink_rpa_core PUBLIC ink windowsapp)
add_executable(ink_rpa WIN32 main.cpp InkRpa.rc)
target_link_libraries(ink_rpa PRIVATE ink_rpa_core)

if(BUILD_TESTING)
    add_executable(ink_rpa_tests tests.cpp InkRpa.rc)
    target_link_libraries(ink_rpa_tests PRIVATE ink_rpa_core)
    add_test(NAME ink_rpa_tests COMMAND ink_rpa_tests)
    set_tests_properties(ink_rpa_tests PROPERTIES TIMEOUT 45)
endif()

