cmake_minimum_required(VERSION 3.25)
project(FNVDomovoi VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Fallout: New Vegas is 32-bit: configure with the x86 preset (-A Win32).")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C++ runtime: the plugin runs on PCs without Visual Studio.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(XNVSE ${CMAKE_SOURCE_DIR}/external/xNVSE)
math(EXPR DOMOVOI_VERSION_NUMBER
    "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
set(DOMOVOI_DEFS DOMOVOI_VERSION="${PROJECT_VERSION}"
    DOMOVOI_VERSION_NUMBER=${DOMOVOI_VERSION_NUMBER}
    _CRT_SECURE_NO_WARNINGS)

# Game-free decisions, shared by the plugin and the tests
add_library(domovoi_rules STATIC src/rules.cpp)
target_include_directories(domovoi_rules PUBLIC src)
target_compile_definitions(domovoi_rules PUBLIC ${DOMOVOI_DEFS})
target_compile_options(domovoi_rules PRIVATE /W4)
target_compile_options(domovoi_rules PUBLIC /utf-8)

# The plugin the game loads (xNVSE headers only; no xNVSE sources are compiled)
add_library(FNV-Domovoi SHARED
    src/main.cpp
    src/domovoi.cpp
    src/game.cpp
    src/settings.cpp
    src/log.cpp
    src/xnvse_shims.cpp
    src/exports.def
)
target_include_directories(FNV-Domovoi PRIVATE ${XNVSE} ${XNVSE}/nvse ${XNVSE}/nvse/nvse)
target_compile_definitions(FNV-Domovoi PRIVATE RUNTIME RUNTIME_VERSION=0x040020D0 _WINDOWS _USRDLL)
target_compile_options(FNV-Domovoi PRIVATE /FInvse/prefix.h /W3 /MP)
target_link_libraries(FNV-Domovoi PRIVATE domovoi_rules)

enable_testing()
add_executable(rules_test tests/rules_test.cpp)
target_link_libraries(rules_test PRIVATE domovoi_rules)
add_test(NAME rules COMMAND rules_test)
