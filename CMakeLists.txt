cmake_minimum_required(VERSION 3.24)
if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
endif()
project(PhantasyStarAlgolClassic VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

# Core runtime library (platform-independent logic: settings, multipliers, HUD layout, CPU contexts, Classic Mode)
add_library(algol_core STATIC
    src/core/multipliers.cpp
    src/hud/layout_calculator.cpp
    src/core/classic_mode.cpp
)
target_include_directories(algol_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/generated_recomp
)
if(WIN32)
    target_compile_definitions(algol_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
    target_compile_options(algol_core PUBLIC /utf-8)
endif()

# Native Windows executable entry point
add_executable(PhantasyStarAlgolClassic
    src/main.cpp
)
target_link_libraries(PhantasyStarAlgolClassic PRIVATE algol_core)
if(WIN32)
    target_link_libraries(PhantasyStarAlgolClassic PRIVATE user32 gdi32 winmm msimg32 gdiplus)
endif()

# Mandatory C++ automated tests via CTest
add_executable(algol_core_tests
    tests/cpp/test_runtime_core.cpp
)
target_link_libraries(algol_core_tests PRIVATE algol_core)

add_test(NAME AlgolCoreUnitTests COMMAND algol_core_tests)
add_test(NAME AlgolExeHeadlessSmoke COMMAND PhantasyStarAlgolClassic --headless-frames 5)
