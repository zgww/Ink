if(NOT WIN32)
    message(FATAL_ERROR "ink requires Win32, Direct2D and DirectWrite")
endif()

file(GLOB sources CONFIGURE_DEPENDS Core/*.cpp Canvas/*.cpp Dialog/*.cpp Layout/*.cpp View/*.cpp Naga/*.cpp)
add_library(ink STATIC ${sources})
target_include_directories(ink PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(ink PUBLIC NAGA_STATIC NOMINMAX UNICODE _UNICODE)
target_link_libraries(ink PUBLIC gc PRIVATE d2d1 dwrite windowscodecs d3d11 dxgi dxguid
    dwmapi comctl32 comdlg32 imm32 user32 gdi32 ole32 shell32 uuid)
if(MSVC)
    target_compile_options(ink PUBLIC /utf-8 PRIVATE /MP)
endif()

foreach(icon arrow-down.png arrow-right.png)
    configure_file(asset/${icon} asset/${icon} COPYONLY)
endforeach()

add_executable(ink_demo WIN32 examples/demo.cpp)
target_link_libraries(ink_demo PRIVATE ink)

# Compile the demonstrations and display their exact source without requiring
# the source tree or an asset directory at runtime.
set(gallery_dir "${CMAKE_CURRENT_SOURCE_DIR}/examples/gallery")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${gallery_dir}/Samples.inc")
file(READ "${gallery_dir}/Samples.inc" GALLERY_SOURCE)
configure_file("${gallery_dir}/SamplesSource.h.in" SamplesSource.h @ONLY)
add_library(ink_gallery_core STATIC examples/gallery/Gallery.cpp examples/gallery/Catalog.cpp examples/gallery/Events.cpp)
target_include_directories(ink_gallery_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(ink_gallery_core PUBLIC ink)
add_executable(ink_gallery WIN32 examples/gallery/main.cpp)
target_link_libraries(ink_gallery PRIVATE ink_gallery_core)

if(BUILD_TESTING)
    add_executable(ink_gallery_tests tests/gallery.cpp)
    target_link_libraries(ink_gallery_tests PRIVATE ink_gallery_core)
    add_test(NAME ink_gallery_tests COMMAND ink_gallery_tests)
    set_tests_properties(ink_gallery_tests PROPERTIES TIMEOUT 90)

    add_executable(ink_tests tests/gui.cpp)
    target_link_libraries(ink_tests PRIVATE ink)
    if(MSVC)
        target_link_options(ink_tests PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:ink>")
    endif()
    add_test(NAME ink_tests COMMAND ink_tests)
    set_tests_properties(ink_tests PROPERTIES TIMEOUT 30)
endif()
