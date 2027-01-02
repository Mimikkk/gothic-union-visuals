cmake_minimum_required(VERSION 3.21)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(zVisuals CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(GENERATE_UNION_API_LIB ON CACHE BOOL "" FORCE)
# one build for each engine: -DENGINE=G2A (Gothic II Night of the Raven, Archolos) or -DENGINE=G1 (Gothic I)
set(ENGINE G2A CACHE STRING "G2A or G1")
set(GOTHIC_API_${ENGINE} ON CACHE BOOL "" FORCE)
add_subdirectory(deps/union-api)
add_subdirectory(deps/gothic-api)

add_library(zVisuals SHARED src/Plugin.cpp src/Light.cpp src/Post.cpp src/Post11.cpp src/Device11.cpp src/Hang11.cpp src/Source11.cpp src/Scene.cpp src/Shadow.cpp src/Grass.cpp src/Litter.cpp src/Rock.cpp src/Profile.cpp src/Sparks.cpp src/Wounds.cpp src/Clutter.cpp src/Waves.cpp src/Ground.cpp src/Round.cpp src/Pieces.cpp src/Memory.cpp src/Panel.cpp src/Life.cpp src/Marks.cpp src/Traces.cpp src/Dents.cpp src/Impact.cpp src/zVisuals.rc)
set_property(SOURCE src/zVisuals.rc PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Shader.hlsl;${CMAKE_CURRENT_SOURCE_DIR}/art/grass.dxt;${CMAKE_CURRENT_SOURCE_DIR}/art/detail0.dxt;${CMAKE_CURRENT_SOURCE_DIR}/art/detail1.dxt;${CMAKE_CURRENT_SOURCE_DIR}/art/detail2.dxt;${CMAKE_CURRENT_SOURCE_DIR}/art/detail3.dxt")
target_link_libraries(zVisuals PRIVATE gothic_api union_api_lib)
# The same warnings in all plugins, and none about the headers of Union (4740: their assembler). 4456 to 4459: a short name may hide another one.
# cargo xtask build --strict makes errors of them
option(STRICT "warnings are errors" OFF)
target_compile_options(zVisuals PRIVATE /bigobj /W4 /wd4996 /wd4740 /wd4456 /wd4457 /wd4458 /wd4459 /utf-8 /external:I${CMAKE_CURRENT_SOURCE_DIR}/deps /external:W0 $<$<BOOL:${STRICT}>:/WX>)
target_compile_definitions(zVisuals PRIVATE _CRT_SECURE_NO_WARNINGS)

# names for the sampling profiler
target_link_options(zVisuals PRIVATE /MAP)

# compiles all shaders without a game: shaders src\Shader.hlsl
add_executable(shaders EXCLUDE_FROM_ALL tests/shaders.cpp src/Source11.cpp)
target_link_libraries(shaders PRIVATE d3dcompiler)
