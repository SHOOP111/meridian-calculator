cmake_minimum_required(VERSION 3.21)
project(Meridian VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MINGW)
    # Use C format specifiers such as %zu on older Windows runtimes too.
    add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
endif()

add_library(meridian STATIC
    src/api.c
    src/catalog.c
    src/commands.c
    src/csv.c
    src/domain.c
    src/eval.c
    src/exact.c
    src/format.c
    src/graph.c
    src/linear.c
    src/numerics.c
    src/operators.c
    src/parser.c
    src/programmer.c
    src/runtime.c
    src/science.c
    src/session.c
    src/stats.c
    src/symbolic.c
    src/uncertainty.c
    src/units.c
    src/workspace.c
)
target_include_directories(meridian PUBLIC include)
if(UNIX)
    target_link_libraries(meridian PUBLIC m)
endif()

option(MERIDIAN_BUILD_CLI "Include the terminal calculator" ON)
if(MERIDIAN_BUILD_CLI)
    add_executable(meridian-cli cli/main.c)
    set_target_properties(meridian-cli PROPERTIES OUTPUT_NAME meridian)
    target_link_libraries(meridian-cli PRIVATE meridian)
    if(MINGW)
        target_link_options(meridian-cli PRIVATE -municode -Wl,--stack,8388608)
    endif()
endif()

if(WIN32)
    option(MERIDIAN_BUILD_STUDIO "Include the Windows desktop calculator" ON)
    if(MERIDIAN_BUILD_STUDIO)
        add_executable(meridian-studio WIN32 src/studio.c)
        target_link_libraries(meridian-studio PRIVATE meridian user32 gdi32)
    endif()
endif()
