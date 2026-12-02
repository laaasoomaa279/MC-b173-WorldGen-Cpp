cmake_minimum_required(VERSION 3.21)
project(MC_b173_WorldGen VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_library(mc_b173_worldgen STATIC
    src/random_noise.cpp
    src/simplex_climate.cpp
    src/terrain_base.cpp
    src/caves.cpp
    src/features_trees.cpp
    src/features_world.cpp
    src/populate.cpp
    src/api.cpp
)

target_include_directories(mc_b173_worldgen
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(mc_b173_worldgen PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(mc_b173_worldgen PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()

add_executable(test_c_abi tests/test_c_abi.c)
target_link_libraries(test_c_abi PRIVATE mc_b173_worldgen)
if(NOT MSVC)
    target_compile_options(test_c_abi PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME c_abi_boundary COMMAND test_c_abi)

add_executable(test_noise_climate tests/test_noise_climate.cpp)
target_link_libraries(test_noise_climate PRIVATE mc_b173_worldgen)
if(NOT MSVC)
    target_compile_options(test_noise_climate PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME noise_and_climate COMMAND test_noise_climate)

add_executable(test_terrain_gen tests/test_terrain_gen.cpp)
target_link_libraries(test_terrain_gen PRIVATE mc_b173_worldgen)
if(NOT MSVC)
    target_compile_options(test_terrain_gen PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME terrain_and_populate COMMAND test_terrain_gen)

add_executable(test_inspect tests/test_inspect.cpp)
target_link_libraries(test_inspect PRIVATE mc_b173_worldgen)
if(NOT MSVC)
    target_compile_options(test_inspect PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME visual_terminal_inspector COMMAND test_inspect --auto)