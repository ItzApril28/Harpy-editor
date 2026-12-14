cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(drawing_tools_for_gd VERSION 1.0.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)

# Local workaround: the Editor Tab API headers can ICE on MSVC 19.50. If a
# prebuilt EditorTabBridge object is supplied, use it instead of compiling that
# one file with the active compiler.
if (DEFINED ENV{DT_BRIDGE_OBJ})
    list(FILTER SOURCES EXCLUDE REGEX "EditorTabBridge\\.cpp$")
endif()

add_library(${PROJECT_NAME} SHARED ${SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE third_party)

# setup_geode_mod defines this for normal builds; defining it here as well keeps
# local/offline builds (where the CLI setup step is skipped) working with _spr.
target_compile_definitions(${PROJECT_NAME} PRIVATE GEODE_MOD_ID="itzapril28.drawing-tools-for-gd")

if (DEFINED ENV{DT_BRIDGE_OBJ})
    target_link_libraries(${PROJECT_NAME} "$ENV{DT_BRIDGE_OBJ}")
endif()

# The Editor Tab API is consumed through its runtime event-export functions,
# so no extra include dirs or import libraries are needed here.

# MSVC 19.50 can crash when several of this mod's translation units are batched
# into a single CL invocation with the Geode precompiled header.
set_target_properties(${PROJECT_NAME} PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)

# Keep each translation unit distinct for MSBuild's CL task batching. Combined
# with the disabled precompiled header above, this avoids a codegen crash that
# newer MSVC toolsets can hit while building this target.
foreach(source ${SOURCES})
    get_filename_component(stem ${source} NAME_WE)
    string(TOUPPER ${stem} stem_upper)
    set_source_files_properties(${source} PROPERTIES COMPILE_DEFINITIONS "DT_TU_${stem_upper}=1")
endforeach()



if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

setup_geode_mod(${PROJECT_NAME})
