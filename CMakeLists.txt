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
    src/annotations/anchor.cpp
    src/annotations/annotation_store.cpp
    src/core/inline.cpp
    src/app/config_store.cpp
    src/core/markdown.cpp
    src/outline/outline_tree.cpp
    src/reader/preview_document.cpp
    src/workspace/workspace_model.cpp
)
target_compile_features(markpad_core PUBLIC cxx_std_17)
target_include_directories(markpad_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_library(markpad_git STATIC
    src/git/git_client.cpp
    src/git/git_service.cpp
)
target_compile_features(markpad_git PUBLIC cxx_std_17)
target_include_directories(markpad_git PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

set(MARKPAD_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon.icns")
add_executable(MarkPad MACOSX_BUNDLE
    src/main.cpp
    src/app/main_frame.cpp
    src/git/history_panel.cpp
    src/outline/outline_panel.cpp
    src/reader/reader_panel.cpp
    src/workspace/file_tree_panel.cpp
    src/ui/theme.cpp
    src/ui/icons.cpp
    src/ui/paint_panel.cpp
    src/ui/controls.cpp
    src/ui/styled_splitter.cpp
    ${MARKPAD_APP_ICON}
)
target_link_libraries(MarkPad PRIVATE markpad_core markpad_git ${wxWidgets_LIBRARIES})
set_source_files_properties(${MARKPAD_APP_ICON} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources"
)
set_target_properties(MarkPad PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "MarkPad"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.markpad.MarkPad"
    MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

function(markpad_add_test name)
    add_executable(test_${name} tests/test_${name}.cpp)
    target_link_libraries(test_${name} PRIVATE markpad_core)
    add_test(NAME ${name} COMMAND test_${name})
endfunction()

markpad_add_test(config_store)
markpad_add_test(smoke)
markpad_add_test(markdown)
markpad_add_test(outline_tree)
markpad_add_test(preview_document)
markpad_add_test(workspace_model)
markpad_add_test(annotations_anchor)
markpad_add_test(annotation_store)

add_executable(test_git_service tests/test_git_service.cpp)
target_link_libraries(test_git_service PRIVATE markpad_git)
add_test(NAME git_service COMMAND test_git_service)
