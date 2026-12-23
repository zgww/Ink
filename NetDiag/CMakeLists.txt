add_library(netdiag_core STATIC Diagnostics.cpp)
target_compile_features(netdiag_core PUBLIC cxx_std_20)
target_compile_definitions(netdiag_core PUBLIC NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_link_libraries(netdiag_core PUBLIC ws2_32 iphlpapi)
if(MSVC)
    target_compile_options(netdiag_core PUBLIC /utf-8)
endif()

add_executable(NetDiag WIN32 main.cpp Dashboard.cpp NetDiag.rc)
target_link_libraries(NetDiag PRIVATE netdiag_core ink)
add_custom_command(TARGET NetDiag POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../MediaPlay/LICENSE-Lucide.txt"
        "$<TARGET_FILE_DIR:NetDiag>/LICENSE-Lucide.txt" VERBATIM)

if(BUILD_TESTING)
    add_executable(netdiag_tests tests/loopback.cpp)
    target_link_libraries(netdiag_tests PRIVATE netdiag_core)
    add_test(NAME netdiag_tests COMMAND netdiag_tests)
    set_tests_properties(netdiag_tests PROPERTIES TIMEOUT 20)
endif()
