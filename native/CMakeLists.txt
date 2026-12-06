cmake_minimum_required(VERSION 3.23)
project(Tekken8AccessNative VERSION 0.1.0 LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build with MSVC for Windows x64 (cmake -A x64).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/utf-8)

include(FetchContent)
FetchContent_Declare(minhook
    URL https://codeload.github.com/TsudaKageyu/minhook/zip/refs/tags/v1.3.4
    URL_HASH SHA256=172708123DAA0C98D20D3A980B16A50BE14AF243DC95DEE6F79C24193AD010E4
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(minhook)

add_library(Tekken8Access.Native SHARED
    src/entry.cpp src/engine.cpp src/unreal.cpp src/speech.cpp src/log.cpp
    src/text.cpp src/widgets.cpp src/reader.cpp src/menus.cpp src/menus_options_news.cpp)
target_include_directories(Tekken8Access.Native PRIVATE src ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/prism)
target_compile_definitions(Tekken8Access.Native PRIVATE TEKKEN_NATIVE_VERSION="${PROJECT_VERSION}")
target_compile_options(Tekken8Access.Native PRIVATE /W4 /EHa)
target_link_libraries(Tekken8Access.Native PRIVATE minhook ole32)

add_executable(scan_test tests/scan_test.cpp src/engine.cpp src/unreal.cpp)
target_include_directories(scan_test PRIVATE src)
target_compile_options(scan_test PRIVATE /W4)

add_executable(text_test tests/text_test.cpp src/text.cpp)
target_include_directories(text_test PRIVATE src)
target_compile_options(text_test PRIVATE /W4)
