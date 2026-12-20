cmake_minimum_required(VERSION 3.21)

project(ModTakerLauncher VERSION 0.1.0 LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Widgets Test)
find_package(ZLIB REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_library(modtaker_core STATIC
    src/core/accounts/account.cpp
    src/core/accounts/account.hpp
    src/core/common/json.cpp
    src/core/common/json.hpp
    src/core/common/result.hpp
    src/core/install/version_installer.cpp
    src/core/install/version_installer.hpp
    src/core/instances/instances.cpp
    src/core/instances/instances.hpp
    src/core/java/java_locator.cpp
    src/core/java/java_locator.hpp
    src/core/launch/command_builder.cpp
    src/core/launch/command_builder.hpp
    src/core/launch/game_process.cpp
    src/core/launch/game_process.hpp
    src/core/launch/native_extractor.cpp
    src/core/launch/native_extractor.hpp
    src/core/launch/installed_version.cpp
    src/core/launch/installed_version.hpp
    src/core/meta/asset_index.cpp
    src/core/meta/asset_index.hpp
    src/core/meta/library_resolver.cpp
    src/core/meta/library_resolver.hpp
    src/core/meta/maven_coordinate.cpp
    src/core/meta/maven_coordinate.hpp
    src/core/meta/rule.cpp
    src/core/meta/rule.hpp
    src/core/meta/version_info.cpp
    src/core/meta/version_info.hpp
    src/core/meta/version_manifest.cpp
    src/core/meta/version_manifest.hpp
    src/core/net/download_queue.cpp
    src/core/net/download_queue.hpp
    src/core/store/content_store.cpp
    src/core/store/content_store.hpp
)
target_include_directories(modtaker_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
target_link_libraries(modtaker_core PUBLIC Qt6::Core Qt6::Network ZLIB::ZLIB)

qt_add_executable(ModTakerLauncher
    src/main.cpp
    src/ui/main_window.cpp
    src/ui/main_window.hpp
)
target_include_directories(ModTakerLauncher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(ModTakerLauncher PRIVATE modtaker_core Qt6::Widgets)

enable_testing()

function(add_modtaker_test target)
    qt_add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE modtaker_core Qt6::Test)
    target_compile_definitions(${target} PRIVATE
        MODTAKER_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    )
    add_test(NAME ${target} COMMAND ${target})
endfunction()

add_modtaker_test(tst_offline_account tests/unit/tst_offline_account.cpp)
add_modtaker_test(tst_metadata tests/unit/tst_metadata.cpp)
add_modtaker_test(tst_rules tests/unit/tst_rules.cpp)
add_modtaker_test(tst_libraries tests/unit/tst_libraries.cpp)
add_modtaker_test(tst_command_builder tests/unit/tst_command_builder.cpp)
add_modtaker_test(tst_java_locator tests/unit/tst_java_locator.cpp)
add_modtaker_test(tst_game_process tests/unit/tst_game_process.cpp)
add_modtaker_test(tst_installed_versions tests/unit/tst_installed_versions.cpp)
add_modtaker_test(tst_native_extractor tests/unit/tst_native_extractor.cpp)
add_modtaker_test(tst_asset_index tests/unit/tst_asset_index.cpp)
add_modtaker_test(tst_download_queue tests/unit/tst_download_queue.cpp)
add_modtaker_test(tst_version_installer tests/unit/tst_version_installer.cpp)
add_modtaker_test(tst_content_store tests/unit/tst_content_store.cpp)
add_modtaker_test(tst_instances tests/unit/tst_instances.cpp)

qt_add_executable(tst_main_window
    tests/unit/tst_main_window.cpp
    src/ui/main_window.cpp
    src/ui/main_window.hpp
)
target_include_directories(tst_main_window PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(tst_main_window PRIVATE modtaker_core Qt6::Widgets Qt6::Test)
target_compile_definitions(tst_main_window PRIVATE
    MODTAKER_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
)
add_test(NAME tst_main_window COMMAND tst_main_window)
set_tests_properties(tst_main_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
