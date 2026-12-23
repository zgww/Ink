add_library(viewer_core STATIC ImageViewerApp.cpp ImageCanvasView.cpp MenuBar.cpp ThumbnailBar.cpp ShellExt.cpp)
target_link_libraries(viewer_core PUBLIC ink PRIVATE advapi32 shell32)
target_include_directories(viewer_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(ImageViewer WIN32 ImageViewer.cpp)
if(MSVC)
    target_link_options(ImageViewer PRIVATE /MAP)
endif()
target_link_libraries(ImageViewer PRIVATE viewer_core shell32)
add_custom_target(viewer_icons
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/icons" "$<TARGET_FILE_DIR:ImageViewer>/icons"
    VERBATIM)
add_dependencies(ImageViewer viewer_icons)

if(BUILD_TESTING)
    add_executable(viewer_tests tests/viewer.cpp)
    target_link_libraries(viewer_tests PRIVATE viewer_core)
    add_dependencies(viewer_tests viewer_icons)
    configure_file(icons/open.png "测试 图片/01 打开.png" COPYONLY)
    configure_file(icons/rotate.png "测试 图片/02 旋转.PNG" COPYONLY)
    add_test(NAME viewer_tests COMMAND viewer_tests)
    set_tests_properties(viewer_tests PROPERTIES TIMEOUT 30)
endif()
