if(NOT EXISTS "${FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    message(STATUS "RemoteDeskClient skipped. Set FFMPEG_ROOT to an FFmpeg shared SDK to enable it.")
    return()
endif()

add_library(remote_desk STATIC ClientApp.cpp RemoteVideoView.cpp Network.cpp ScreenCapture.cpp
    VideoEncoder.cpp Input.cpp ../RemoteDeskProtocol.h)
target_include_directories(remote_desk PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE "${FFMPEG_ROOT}/include")
target_link_libraries(remote_desk PUBLIC ink PRIVATE ws2_32 d3d11 dxgi)
set(runtime_files "${FFMPEG_ROOT}/LICENSE.txt")
foreach(lib avcodec avutil swscale swresample)
    target_link_libraries(remote_desk PRIVATE "${FFMPEG_ROOT}/lib/${lib}.lib")
    file(GLOB dll CONFIGURE_DEPENDS "${FFMPEG_ROOT}/bin/${lib}-*.dll")
    list(APPEND runtime_files ${dll})
endforeach()
add_custom_target(remote_desk_runtime
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${runtime_files} "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/"
    VERBATIM)
add_dependencies(remote_desk remote_desk_runtime)
add_executable(RemoteDeskClient main.cpp)
target_link_libraries(RemoteDeskClient PRIVATE remote_desk)

if(BUILD_TESTING)
    add_executable(remote_desk_tests tests/session.cpp)
    target_link_libraries(remote_desk_tests PRIVATE remote_desk)
    add_dependencies(remote_desk_tests RemoteDeskServer)
    add_test(NAME remote_desk_tests COMMAND powershell -NoProfile -NonInteractive
        -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/loopback.ps1"
        "$<TARGET_FILE:RemoteDeskServer>" "$<TARGET_FILE:remote_desk_tests>")
    set_tests_properties(remote_desk_tests PROPERTIES TIMEOUT 40 RUN_SERIAL TRUE)
endif()
