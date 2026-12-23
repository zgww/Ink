if(NOT EXISTS "${FFMPEG_ROOT}/include/libavformat/avformat.h")
    message(STATUS "MediaPlay skipped. Set FFMPEG_ROOT to an FFmpeg shared SDK to enable it.")
    return()
endif()

add_library(media_engine STATIC Player.cpp)
target_include_directories(media_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE "${FFMPEG_ROOT}/include")
target_compile_features(media_engine PUBLIC cxx_std_20)
target_compile_options(media_engine PUBLIC /utf-8)
target_compile_definitions(media_engine PRIVATE NOMINMAX)
target_link_libraries(media_engine PRIVATE xaudio2 ole32)
set(runtime_files "${FFMPEG_ROOT}/LICENSE.txt" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE-Lucide.txt")
foreach(lib avformat avcodec swscale swresample avutil)
    target_link_libraries(media_engine PRIVATE "${FFMPEG_ROOT}/lib/${lib}.lib")
    file(GLOB dll CONFIGURE_DEPENDS "${FFMPEG_ROOT}/bin/${lib}-*.dll")
    list(APPEND runtime_files ${dll})
endforeach()
add_custom_target(media_runtime
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${runtime_files} "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/"
    VERBATIM)
add_executable(MediaPlay WIN32 main.cpp PlayerView.cpp MediaPlay.rc)
target_link_libraries(MediaPlay PRIVATE ink media_engine)
add_dependencies(MediaPlay media_runtime)

if(BUILD_TESTING AND EXISTS "${FFMPEG_ROOT}/bin/ffmpeg.exe")
    add_executable(playback_tests tests/playback.cpp)
    target_link_libraries(playback_tests PRIVATE media_engine)
    add_dependencies(playback_tests media_runtime)
    add_test(NAME media_samples COMMAND "${FFMPEG_ROOT}/bin/ffmpeg.exe"
        -nostdin -v error -y -f lavfi -i testsrc2=size=320x180:rate=25:duration=3
        -f lavfi -i sine=frequency=440:sample_rate=44100:duration=3
        -map 0:v -map 1:a -c:v mpeg4 -c:a aac "播放 test.mp4"
        -map 1:a -c:a pcm_s16le tone.wav -map 0:v -c:v mpeg4 silent.mp4)
    set_tests_properties(media_samples PROPERTIES FIXTURES_SETUP clips TIMEOUT 20)
    add_test(NAME playback_tests COMMAND playback_tests)
    add_executable(player_window_tests tests/window.cpp PlayerView.cpp)
    target_link_libraries(player_window_tests PRIVATE ink media_engine)
    add_dependencies(player_window_tests media_runtime)
    add_test(NAME player_window_tests COMMAND player_window_tests)
    set_tests_properties(playback_tests player_window_tests PROPERTIES FIXTURES_REQUIRED clips TIMEOUT 60)
endif()
