cmake_minimum_required(VERSION 3.20)
project(MarkPad VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()

find_package(wxWidgets REQUIRED COMPONENTS core base stc webview)
include(${wxWidgets_USE_FILE})

# 纯逻辑目标：不链接 wxWidgets
add_library(markpad_core STATIC
    src/core/inline.cpp
    src/core/markdown.cpp
    src/reader/preview_document.cpp
)
target_compile_features(markpad_core PUBLIC cxx_std_17)
target_include_directories(markpad_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_library(markpad_git INTERFACE)
target_compile_features(markpad_git INTERFACE cxx_std_17)
target_include_directories(markpad_git INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(MarkPad MACOSX_BUNDLE
    src/main.cpp
    src/reader/reader_panel.cpp
)
target_link_libraries(MarkPad PRIVATE markpad_core ${wxWidgets_LIBRARIES})
set_target_properties(MarkPad PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "MarkPad"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.markpad.MarkPad"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

function(markpad_add_test name)
    add_executable(test_${name} tests/test_${name}.cpp)
    target_link_libraries(test_${name} PRIVATE markpad_core)
    add_test(NAME ${name} COMMAND test_${name})
endfunction()

markpad_add_test(smoke)
markpad_add_test(markdown)
markpad_add_test(preview_document)
