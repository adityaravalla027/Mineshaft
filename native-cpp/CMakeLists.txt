cmake_minimum_required(VERSION 3.28)
project(MineshaftNative VERSION 0.22.1 LANGUAGES CXX)

option(MINESHAFT_BUILD_TESTS "Build automated tests" ON)
option(MINESHAFT_FETCH_CATCH2 "Fetch Catch2 when no package is installed (requires network)" OFF)
option(MINESHAFT_ENABLE_VULKAN "Enable the Vulkan 1.3 client backend (Milestone 2+)" OFF)
option(MINESHAFT_ENABLE_SANITIZERS "Enable address and undefined-behavior sanitizers" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# This milestone does not use C++ named modules; avoid requiring compiler scanner binaries.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

function(mineshaft_configure_target target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
        if(CMAKE_BUILD_TYPE STREQUAL "Release")
            target_compile_options(${target} PRIVATE /O2 /arch:AVX2)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor)
        if(CMAKE_BUILD_TYPE STREQUAL "Release")
            target_compile_options(${target} PRIVATE -O3 -march=native)
        endif()
    endif()
    if(MINESHAFT_ENABLE_SANITIZERS AND NOT MSVC)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

add_library(mineshaft_core STATIC
    src/core/simulation_clock.cpp
    src/core/world_origin.cpp
    src/generation/seed.cpp
    src/generation/job_scheduler.cpp
    src/lighting/reference_lighting.cpp
    src/persistence/region_codec.cpp
    src/persistence/region_file.cpp
    src/persistence/world_manifest.cpp
    src/generation/terrain_generator.cpp
    src/render/staging_ring.cpp
    src/world/subchunk.cpp
    src/world/chunk_column.cpp
    src/world/stable_hash.cpp
    src/world/greedy_mesher.cpp
    src/world/neighborhood_snapshot.cpp
    src/world/voxel_raycast.cpp
    src/game/game_runtime.cpp
    src/game/inventory.cpp
    src/game/block_registry.cpp
    src/game/survival.cpp
    src/game/mining.cpp
    src/game/crafting.cpp
    src/game/voxel_world.cpp
)
target_include_directories(mineshaft_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(mineshaft_core PUBLIC cxx_std_20)
target_compile_definitions(mineshaft_core PUBLIC MINESHAFT_VERSION_STRING="${PROJECT_VERSION}")
mineshaft_configure_target(mineshaft_core)

add_executable(mineshaft_headless src/main.cpp)
target_link_libraries(mineshaft_headless PRIVATE mineshaft_core)
mineshaft_configure_target(mineshaft_headless)

if(MINESHAFT_ENABLE_VULKAN)
    find_package(Vulkan 1.3 REQUIRED)
    find_package(glfw3 3.4 CONFIG REQUIRED)
    find_package(glm CONFIG REQUIRED)
    target_compile_definitions(mineshaft_core PUBLIC MINESHAFT_ENABLE_VULKAN=1 GLM_FORCE_RADIANS GLM_FORCE_DEPTH_ZERO_TO_ONE)
    message(STATUS "Vulkan SDK: ${Vulkan_VERSION}; SDK discovery passed; renderer implementation is Milestone 2")
endif()

if(MINESHAFT_BUILD_TESTS)
    find_package(Threads REQUIRED)
    enable_testing()
    find_package(Catch2 3 QUIET)
    if(NOT Catch2_FOUND AND MINESHAFT_FETCH_CATCH2)
        include(FetchContent)
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.8.1
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(Catch2)
    endif()

    if(Catch2_FOUND OR TARGET Catch2::Catch2WithMain)
        add_executable(mineshaft_tests
            tests/test_milestone1_catch2.cpp
            tests/test_render_foundation_catch2.cpp
            tests/test_world_foundation_catch2.cpp
            tests/test_chunk_column_catch2.cpp
            tests/test_world_hash_catch2.cpp
            tests/test_lighting_reference_catch2.cpp
            tests/test_world_generation_catch2.cpp
            tests/test_generation_scheduler_catch2.cpp
            tests/test_neighborhood_snapshot_catch2.cpp
            tests/test_region_codec_catch2.cpp
            tests/test_region_file_catch2.cpp
            tests/test_world_manifest_catch2.cpp
            tests/test_voxel_world_catch2.cpp
            tests/test_inventory_catch2.cpp
            tests/test_survival_catch2.cpp
            tests/test_mining_catch2.cpp
            tests/test_crafting_catch2.cpp
            tests/test_world_features_catch2.cpp
        )
        target_link_libraries(mineshaft_tests PRIVATE mineshaft_core Catch2::Catch2WithMain Threads::Threads)
        mineshaft_configure_target(mineshaft_tests)
        include(CTest)
        include(Catch)
        catch_discover_tests(mineshaft_tests)
        message(STATUS "Tests: Catch2 v3")
        add_executable(mineshaft_crafting_tests tests/test_crafting_offline.cpp)
        target_link_libraries(mineshaft_crafting_tests PRIVATE mineshaft_core)
        mineshaft_configure_target(mineshaft_crafting_tests)
        add_test(NAME mineshaft_crafting_offline COMMAND mineshaft_crafting_tests)
        add_executable(mineshaft_world_features_tests tests/test_world_features_offline.cpp)
        target_link_libraries(mineshaft_world_features_tests PRIVATE mineshaft_core)
        mineshaft_configure_target(mineshaft_world_features_tests)
        add_test(NAME mineshaft_world_features_offline COMMAND mineshaft_world_features_tests)
    else()
        add_executable(mineshaft_tests tests/test_native_offline.cpp)
        target_link_libraries(mineshaft_tests PRIVATE mineshaft_core Threads::Threads)
        mineshaft_configure_target(mineshaft_tests)
        add_test(NAME mineshaft_native_offline COMMAND mineshaft_tests)
        add_executable(mineshaft_crafting_tests tests/test_crafting_offline.cpp)
        target_link_libraries(mineshaft_crafting_tests PRIVATE mineshaft_core)
        mineshaft_configure_target(mineshaft_crafting_tests)
        add_test(NAME mineshaft_crafting_offline COMMAND mineshaft_crafting_tests)
        add_executable(mineshaft_world_features_tests tests/test_world_features_offline.cpp)
        target_link_libraries(mineshaft_world_features_tests PRIVATE mineshaft_core)
        mineshaft_configure_target(mineshaft_world_features_tests)
        add_test(NAME mineshaft_world_features_offline COMMAND mineshaft_world_features_tests)
        message(WARNING "Catch2 not installed and network fetch disabled; building the dependency-free offline test runner. CI uses Catch2 v3.")
    endif()
endif()
