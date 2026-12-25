# Windows subset of https://github.com/trailofbits/pe-parse (166ced0e1417892b2b6381b69aeee6363941af69).
add_library(screentool_pe STATIC third_party/pe-parse/src/parse.cpp
    third_party/pe-parse/src/buffer.cpp third_party/pe-parse/src/unicode_winapi.cpp)
target_include_directories(screentool_pe PUBLIC third_party/pe-parse/include)
target_compile_features(screentool_pe PRIVATE cxx_std_17)
enable_language(C)
# Project Nayuki v1.8.0 and dlbeer/quirc v1.2.
add_library(screentool_qr STATIC third_party/qrcodegen/qrcodegen.cpp third_party/quirc/quirc.c
    third_party/quirc/decode.c third_party/quirc/identify.c third_party/quirc/version_db.c)
target_compile_features(screentool_qr PRIVATE c_std_11 cxx_std_17)
# cpp-httplib v0.72.0 and MD4C v0.6.0 (vendored for offline builds).
add_library(screentool_core STATIC Store.cpp Ocr.cpp Desktop.cpp Inspect.cpp PeStructure.cpp Resources.cpp Diagnostics.cpp SystemTools.cpp Qr.cpp Recording.cpp
    StaticServer.cpp Heju.cpp Communication.cpp Ssh.cpp third_party/md4c/md4c.c ImageMetadata.cpp third_party/lodepng/lodepng.cpp)
# LodePNG 95678a980e3f3d5633fa4a58a8d3e7b3854d64ee for PNG text chunks.
target_link_libraries(screentool_core PRIVATE winhttp advapi32 propsys windowscodecs)
target_link_libraries(screentool_core PUBLIC snip_core winsqlite3 windowsapp PRIVATE screentool_pe screentool_qr rstrtmgr uiautomationcore oleaut32 mfplat mfreadwrite mfuuid iphlpapi ws2_32)
target_include_directories(screentool_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_library(screentool_ui STATIC Hub.cpp Interface.cpp Notes.cpp TreePanel.cpp Floating.cpp InkInspector.cpp Markdown.cpp)
target_link_libraries(screentool_ui PUBLIC screentool_core PRIVATE shlwapi)
add_executable(ScreenTool WIN32 main.cpp ScreenTool.rc)
target_link_libraries(ScreenTool PRIVATE screentool_ui)
add_custom_command(TARGET ScreenTool POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lodepng/LICENSE"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-lodepng.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/httplib/LICENSE"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-httplib.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c/LICENSE.md"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-md4c.md"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/quirc/LICENSE"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-quirc.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qrcodegen/LICENSE"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-qrcodegen.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../MediaPlay/LICENSE-Lucide.txt"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-Lucide.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pe-parse/LICENSE"
        "$<TARGET_FILE_DIR:ScreenTool>/LICENSE-pe-parse.txt" VERBATIM)
if(BUILD_TESTING)
    add_executable(screentool_tests tests/tools.cpp ScreenTool.rc)
    target_link_libraries(screentool_tests PRIVATE screentool_ui)
    add_test(NAME screentool_tests COMMAND screentool_tests)
    add_test(NAME screentool_http_tests COMMAND screentool_tests --static-files)
    set_tests_properties(screentool_tests screentool_http_tests PROPERTIES TIMEOUT 30)
    add_executable(screentool_ui_tests tests/interface.cpp ScreenTool.rc)
    target_link_libraries(screentool_ui_tests PRIVATE screentool_ui)
    add_test(NAME screentool_ui_tests COMMAND screentool_ui_tests)
    set_tests_properties(screentool_ui_tests PROPERTIES TIMEOUT 30)
endif()
