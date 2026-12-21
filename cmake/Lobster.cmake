# Lobster scripting: interpreter library, TreeSheets bindings, script installation and the
# script reference target. Included from the top-level CMakeLists.txt when ENABLE_LOBSTER is ON,
# after the TreeSheets target and the TREESHEETS_*DIR install variables have been defined.

FetchContent_Declare(
    lobster
    URL https://github.com/aardappel/lobster/archive/refs/tags/v2026.9.tar.gz
    URL_HASH SHA256=4f1de38fb65faf654092c407b2420411a6bfae0cdce186a97844e5f200a399ac
)
FetchContent_MakeAvailable(lobster)

## lobster (script interpreter)

add_library(lobster STATIC
    ${lobster_SOURCE_DIR}/dev/external/flatbuffers/src/idl_gen_text.cpp
    ${lobster_SOURCE_DIR}/dev/external/flatbuffers/src/idl_parser.cpp
    ${lobster_SOURCE_DIR}/dev/external/flatbuffers/src/util.cpp
    ${lobster_SOURCE_DIR}/dev/src/builtindoc.cpp
    ${lobster_SOURCE_DIR}/dev/src/builtins.cpp
    ${lobster_SOURCE_DIR}/dev/src/compiler.cpp
    ${lobster_SOURCE_DIR}/dev/src/file.cpp
    ${lobster_SOURCE_DIR}/dev/src/tcp.cpp
    ${lobster_SOURCE_DIR}/dev/src/pakfile.cpp
    ${lobster_SOURCE_DIR}/dev/src/lobsterreader.cpp
    ${lobster_SOURCE_DIR}/dev/src/platform.cpp
    ${lobster_SOURCE_DIR}/dev/src/simplex.cpp
    ${lobster_SOURCE_DIR}/dev/src/vm.cpp
    ${lobster_SOURCE_DIR}/dev/src/vmdata.cpp
    ${lobster_SOURCE_DIR}/dev/src/tccbind.cpp
    ${lobster_SOURCE_DIR}/dev/external/libtcc/libtcc.c)
if(MSVC)
    target_sources(lobster PRIVATE
        ${lobster_SOURCE_DIR}/dev/include/StackWalker/StackWalker.cpp
        ${lobster_SOURCE_DIR}/dev/include/StackWalker/StackWalkerHelpers.cpp)
endif()
target_include_directories(lobster PUBLIC
    ${lobster_SOURCE_DIR}/dev/src
    ${lobster_SOURCE_DIR}/dev/include
    ${lobster_SOURCE_DIR}/dev/external
    ${lobster_SOURCE_DIR}/dev/external/libtcc)
target_compile_definitions(lobster PRIVATE "LOBSTER_ENGINE=0")
if(WIN32 AND NOT MSVC)
    # Text-to-speech in platform.cpp needs the SAPI GUIDs and tcp.cpp Winsock, which MSVC
    # links through #pragma comment(lib).
    target_link_libraries(lobster PUBLIC sapi ws2_32)
endif()

## lobster-impl (provider of TreeSheets functions in lobster)

add_library(lobster-impl STATIC src/lobster_impl.cpp)
target_link_libraries(lobster-impl PUBLIC lobster)

target_link_libraries(TreeSheets PRIVATE lobster-impl)
target_compile_definitions(TreeSheets PRIVATE "ENABLE_LOBSTER=1")

# The standard modules that scripts import (see TreeSheetsLoader in src/treesheets_impl.h)
treesheets_embed_files(TreeSheets lobster "${lobster_SOURCE_DIR}"
    modules/std.lobster modules/stdtype.lobster modules/vec.lobster modules/color.lobster)

## Installation

install(DIRECTORY TS/scripts DESTINATION ${TREESHEETS_PKGDATADIR})

## Script reference

# Target to regenerate the Lobster script reference from the builtin functions registered in the
# TreeSheets executable (needs a display, as the application is started to dump the documentation):
#   cmake --build <builddir> --target update-script-reference
add_custom_target(
    update-script-reference
    COMMAND ${CMAKE_COMMAND}
        "-DTREESHEETS_EXE=$<TARGET_FILE:TreeSheets>"
        "-DSCRIPTS_SRC=${CMAKE_CURRENT_SOURCE_DIR}/TS/scripts"
        "-DOUTPUT=${CMAKE_CURRENT_SOURCE_DIR}/TS/docs/script_reference.html"
        -P "${CMAKE_CURRENT_LIST_DIR}/UpdateScriptReference.cmake"
    DEPENDS TreeSheets
    COMMENT "Updating TS/docs/script_reference.html from the builtin function documentation"
    VERBATIM
)
