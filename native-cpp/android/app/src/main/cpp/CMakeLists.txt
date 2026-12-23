cmake_minimum_required(VERSION 3.28)
project(MineshaftAndroid LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(NATIVE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../..")
set(ANDROID_NATIVE_APP_GLUE "${ANDROID_NDK}/sources/android/native_app_glue")

add_library(android_native_app_glue STATIC "${ANDROID_NATIVE_APP_GLUE}/android_native_app_glue.c")
target_include_directories(android_native_app_glue PUBLIC "${ANDROID_NATIVE_APP_GLUE}")

add_library(mineshaft_android SHARED
    android_main.cpp
    "${NATIVE_ROOT}/src/generation/seed.cpp"
    "${NATIVE_ROOT}/src/generation/terrain_generator.cpp"
    "${NATIVE_ROOT}/src/game/game_runtime.cpp"
    "${NATIVE_ROOT}/src/game/inventory.cpp"
    "${NATIVE_ROOT}/src/game/block_registry.cpp"
    "${NATIVE_ROOT}/src/game/survival.cpp"
    "${NATIVE_ROOT}/src/game/mining.cpp"
    "${NATIVE_ROOT}/src/game/crafting.cpp"
    "${NATIVE_ROOT}/src/game/voxel_world.cpp"
    "${NATIVE_ROOT}/src/world/subchunk.cpp"
    "${NATIVE_ROOT}/src/world/chunk_column.cpp"
    "${NATIVE_ROOT}/src/world/greedy_mesher.cpp"
    "${NATIVE_ROOT}/src/world/neighborhood_snapshot.cpp"
    "${NATIVE_ROOT}/src/world/voxel_raycast.cpp"
)
target_include_directories(mineshaft_android PRIVATE "${NATIVE_ROOT}/include")
target_compile_options(mineshaft_android PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
)
target_compile_definitions(mineshaft_android PRIVATE MINESHAFT_VERSION_STRING="0.22.1")
target_link_libraries(mineshaft_android PRIVATE
    android_native_app_glue android log EGL GLESv3
)
