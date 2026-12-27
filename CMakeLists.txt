# Newer CMake versions use the behavior of 3.31, which e.g. drops repeats of the static wx libraries
# on the link line (Apple's ld warns about them) and normalizes install() destinations.
cmake_minimum_required(VERSION 3.25...3.31)

### Project

set(TREESHEETS_VERSION "" CACHE STRING "Version string (e.g., 1.2.3). Leave empty for auto-timestamp.")

if("${TREESHEETS_VERSION}" STREQUAL "")
    string(TIMESTAMP TREESHEETS_VERSION "%y%m%d.%H%M" UTC)
    message(STATUS "Auto-generated version: ${TREESHEETS_VERSION}")
else()
    string(REGEX REPLACE "^v" "" TREESHEETS_VERSION "${TREESHEETS_VERSION}") # Tags are vX.Y.Z
    message(STATUS "User-defined version: ${TREESHEETS_VERSION}")
endif()

project(TreeSheets
    DESCRIPTION "A free-form hierarchical data organizer"
    HOMEPAGE_URL "https://github.com/aardappel/treesheets"
    VERSION "${TREESHEETS_VERSION}")

### Options

# Lobster runs scripts through its libtcc JIT, and libtcc only has code generators for these
# CPUs (see TCC_IS_NATIVE in tcc.h). Elsewhere tccrun.c is not compiled and the link fails,
# so default to building without Lobster there.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(i[3-6]86|x86_64|amd64|AMD64|arm.*|aarch64|ARM64|riscv64)$")
    set(TREESHEETS_LOBSTER_DEFAULT ON)
else()
    set(TREESHEETS_LOBSTER_DEFAULT OFF)
endif()
option(ENABLE_LOBSTER "Enable Lobster scripting" ${TREESHEETS_LOBSTER_DEFAULT})
if(NOT ENABLE_LOBSTER)
    message(STATUS "Lobster scripting disabled (no libtcc backend for ${CMAKE_SYSTEM_PROCESSOR}, or ENABLE_LOBSTER=OFF)")
endif()
option(ENABLE_WXPDFDOC "Enable direct PDF Export" ON)
option(ENABLE_IPO "Enable interprocedural/link time optimization" ON)
option(ENABLE_CLANG_TIDY "Run clang-tidy linter" OFF)
option(ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(TREESHEETS_BUNDLE_WXWIDGETS "Always build wxWidgets from source as static libraries linked into TreeSheets, without installing them" OFF)
# The cells alone as a shared library for other frontends (see src/core.h and mobile/), with just
# the base library of wxWidgets, instead of TreeSheets.
option(TREESHEETS_CORE_ONLY "Build only the library TreeSheetsCore, for other frontends" OFF)
if(LINUX OR BSD)
    option(TREESHEETS_RELOCATABLE_INSTALLATION "Install data relative to the TreeSheets binary, instead of respecting the Filesystem Hierarchy Standard" OFF)
endif()

### Settings

set(CMAKE_CXX_STANDARD 20)
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(ENABLE_IPO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT iporesult OUTPUT output)
    if(iporesult)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    else()
        message(WARNING "IPO is not supported: ${output}")
    endif()
endif()

## Compiler-specific

# With MSVC, link wxWidgets and the C++ runtime statically by default, so that TreeSheets.exe needs
# no DLLs or VC++ redistributable. -DwxBUILD_SHARED=ON uses DLLs for both, since they must match.
if(MSVC)
    set(wxBUILD_SHARED OFF CACHE BOOL "Build wx libraries as shared libs")
    if(NOT wxBUILD_SHARED)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# Silence warnings in GCC that contain lots of false positives (also in the dependencies)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(
        "$<$<COMPILE_LANGUAGE:CXX>:-Wno-array-bounds;-Wno-stringop-overflow;-Wno-maybe-uninitialized>")
endif()

### wxWidgets

# Exclude unused libraries
foreach(option WEBVIEW STC RIBBON PROPGRID RICHTEXT MEDIACTRL)
    set(wxUSE_${option} FALSE)
endforeach()
# wxWebRequest checks for updates, with libcurl where the system has no backend of its own.
# wxWidgets switches both off in the cache when it can't find libcurl, so try again each time.
if(UNIX AND NOT APPLE AND NOT TREESHEETS_CORE_ONLY)
    set(wxUSE_WEBREQUEST ON CACHE BOOL "" FORCE)
    set(wxUSE_WEBREQUEST_CURL ON CACHE BOOL "" FORCE)
endif()
# Bundle wxWidgets statically into the executable, so none of its libraries or headers are installed
if(TREESHEETS_BUNDLE_WXWIDGETS)
    set(wxBUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(wxBUILD_INSTALL OFF CACHE BOOL "" FORCE)
endif()
# wxWidgets only declares wxBUILD_SHARED when it's configured below, so declare it here with its
# default (shared, unless BUILD_SHARED_LIBS says otherwise) to see the value it will use.
if(DEFINED BUILD_SHARED_LIBS)
    set(wxBUILD_SHARED ${BUILD_SHARED_LIBS} CACHE BOOL "Build wx libraries as shared libs")
else()
    set(wxBUILD_SHARED ON CACHE BOOL "Build wx libraries as shared libs")
endif()
if(NOT wxBUILD_SHARED)
    set(wxUSE_HTML FALSE)
    set(wxUSE_WXHTML_HELP FALSE)
endif()

if(TREESHEETS_CORE_ONLY)
    set(wxUSE_GUI OFF CACHE BOOL "" FORCE)
    set(wxUSE_WEBREQUEST OFF CACHE BOOL "" FORCE)
    set(wxUSE_SECRETSTORE OFF CACHE BOOL "" FORCE)
    set(wxBUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(wxBUILD_INSTALL OFF CACHE BOOL "" FORCE)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    # wxWidgets links Threads::Threads, but on Android, where they are in libc, doesn't look for it.
    if(ANDROID)
        add_library(Threads::Threads INTERFACE IMPORTED)
    endif()
    # Without the GUI, wxWidgets doesn't tell its base library on iOS that it's not on macOS. It finds
    # the libraries of one SDK, devices or simulator, so it uses its own zlib and regex libraries,
    # and CoreFoundation rather than iconv.
    if(IOS)
        add_compile_definitions(__WXOSX_IPHONE__)
        set(wxUSE_SYS_LIBS OFF CACHE BOOL "" FORCE)
        set(wxUSE_LIBICONV OFF CACHE BOOL "" FORCE)
    endif()
    # What the browser has no equivalent of.
    if(EMSCRIPTEN)
        foreach(option FSWATCHER SOCKETS THREADS URL FS_INET PROTOCOL PROTOCOL_HTTP PROTOCOL_FTP
                       PROTOCOL_FILE)
            set(wxUSE_${option} OFF CACHE BOOL "" FORCE)
        endforeach()
    endif()
endif()

include(FetchContent)

# Use an installed wxWidgets if there is one, unless it's to be bundled, as in the library
if(NOT TREESHEETS_BUNDLE_WXWIDGETS AND NOT TREESHEETS_CORE_ONLY)
    set(wxwidgets_find_package_args FIND_PACKAGE_ARGS 3.4.0 NAMES wxWidgets)
endif()
FetchContent_Declare(
    wxwidgets
    URL https://github.com/wxWidgets/wxWidgets/releases/download/v3.4.0/wxWidgets-3.4.0.tar.bz2
    URL_HASH SHA256=e23668b201f7be4379db70006e307414657a1739300c3720f5915947533031f9
    ${wxwidgets_find_package_args}
)
FetchContent_MakeAvailable(wxwidgets)

include(cmake/Monocypher.cmake)
include(cmake/Unibreak.cmake)

# The cells without the GUI (wxUSE_GUI=0), as a library for other frontends (see src/main.cpp).
# Otherwise only compiled when asked for, to check that they do without the GUI.
if(EMSCRIPTEN)
    # TreeSheetsCore.js, which loads TreeSheetsCore.wasm, see mobile/lib/web/ffi.dart. The stack is
    # that of the desktop, as grids in grids take more than the 64 KB it has by default.
    add_executable(TreeSheetsCore src/main.cpp)
    target_link_options(TreeSheetsCore PRIVATE -sMODULARIZE -sEXPORT_NAME=TreeSheetsCore
        -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH -sALLOW_TABLE_GROWTH -sSTACK_SIZE=8MB
        -sEXPORTED_FUNCTIONS=_malloc,_free
        -sEXPORTED_RUNTIME_METHODS=addFunction,HEAP32,HEAPU8,FS)
elseif(TREESHEETS_CORE_ONLY)
    add_library(TreeSheetsCore SHARED src/main.cpp)
else()
    add_library(TreeSheetsCore OBJECT EXCLUDE_FROM_ALL src/main.cpp)
endif()
target_compile_definitions(TreeSheetsCore PRIVATE wxUSE_GUI=0)
# The tutorials of the app, see ts_tutorial() in src/capi.h
include(cmake/EmbedFiles.cmake)
treesheets_embed_files(TreeSheetsCore tutorials "${CMAKE_CURRENT_SOURCE_DIR}/TS"
    examples/app-tutorial*.cts)
target_link_libraries(TreeSheetsCore PRIVATE wx::base monocypher unibreak)
if(IOS)
    # Apps on iOS hold their libraries as frameworks, which the App Store takes only with a version
    # and with the reasons for what they use of the system.
    set(privacy_info "${CMAKE_CURRENT_SOURCE_DIR}/mobile/ios/PrivacyInfo.xcprivacy")
    target_sources(TreeSheetsCore PRIVATE "${privacy_info}")
    set_target_properties(TreeSheetsCore PROPERTIES FRAMEWORK TRUE RESOURCE "${privacy_info}"
                          MACOSX_FRAMEWORK_IDENTIFIER com.strlen.TreeSheetsCore
                          MACOSX_FRAMEWORK_SHORT_VERSION_STRING 1.0
                          MACOSX_FRAMEWORK_BUNDLE_VERSION 1)
    target_link_libraries(TreeSheetsCore PRIVATE "-framework Foundation")  # which wx::base uses
endif()
set_target_properties(TreeSheetsCore PROPERTIES CXX_VISIBILITY_PRESET hidden)
if(TREESHEETS_CORE_ONLY)
    # Only the functions of src/capi.h, not those of the static libraries.
    if(NOT APPLE AND NOT MSVC AND NOT EMSCRIPTEN)
        target_link_options(TreeSheetsCore PRIVATE -Wl,--exclude-libs,ALL)
    endif()
    return()
endif()

# Regression tests of what the cells draw, see tests/render.cpp. update-render-tests stores what they
# draw now as what is expected.
add_executable(RenderTest EXCLUDE_FROM_ALL tests/render.cpp)
target_link_libraries(RenderTest PRIVATE TreeSheetsCore)
file(GLOB render_documents "${CMAKE_CURRENT_SOURCE_DIR}/TS/examples/*.cts")
list(FILTER render_documents EXCLUDE REGEX "(tutorial|reference|test)-") # translations
set(render_expected "${CMAKE_CURRENT_SOURCE_DIR}/tests/render")
add_custom_target(test-render
    COMMAND RenderTest "${render_expected}" ${render_documents} VERBATIM)
add_custom_target(update-render-tests
    COMMAND RenderTest -u "${render_expected}" ${render_documents} VERBATIM)

### TreeSheets executable

# List headers in IDE projects; they are compiled through main.cpp.
file(GLOB treesheets_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
add_executable(TreeSheets src/main.cpp ${treesheets_headers})

target_compile_definitions(TreeSheets PRIVATE "PACKAGE_VERSION=\"${TREESHEETS_VERSION}\"")
target_link_libraries(TreeSheets PRIVATE wx::aui wx::adv wx::core wx::xml wx::net monocypher unibreak)
# The random salts and nonces come from the OS: BCryptGenRandom on Windows, arc4random_buf on Apple
# systems, getentropy elsewhere.
if(WIN32)
    target_link_libraries(TreeSheets PRIVATE bcrypt)
endif()
target_precompile_headers(TreeSheets PRIVATE src/stdafx.h)

# Compile the images, translations, tutorials and operation references into the executable (see
# src/wxtools.h)
treesheets_embed_files(TreeSheets images "${CMAKE_CURRENT_SOURCE_DIR}/TS/images" *.png *.svg)
treesheets_embed_files(TreeSheets translations "${CMAKE_CURRENT_SOURCE_DIR}/TS/translations" *.mo)
treesheets_embed_files(TreeSheets examples "${CMAKE_CURRENT_SOURCE_DIR}/TS"
    examples/tutorial*.cts examples/operation-reference*.cts)
# Also embed the translations of wxWidgets itself (stock buttons and dialogs, the macOS application
# menu) for these languages, named like ours so that both get the same language. An installed
# wxWidgets comes with its own.
if(wxwidgets_SOURCE_DIR)
    set(wxtranslations_dir "${CMAKE_CURRENT_BINARY_DIR}/wxtranslations")
    file(GLOB languages RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/TS/translations"
         "${CMAKE_CURRENT_SOURCE_DIR}/TS/translations/*/ts.po")
    foreach(language IN LISTS languages)
        cmake_path(GET language PARENT_PATH language)
        string(REGEX REPLACE "_.*" "" base "${language}")
        file(GLOB catalog "${wxwidgets_SOURCE_DIR}/locale/${language}.mo")
        if(NOT catalog)
            file(GLOB catalog "${wxwidgets_SOURCE_DIR}/locale/${base}.mo"
                 "${wxwidgets_SOURCE_DIR}/locale/${base}_*.mo")
        endif()
        if(catalog)
            list(GET catalog 0 catalog)
            configure_file("${catalog}" "${wxtranslations_dir}/${language}/wxstd.mo" COPYONLY)
        endif()
    endforeach()
    treesheets_embed_files(TreeSheets wxtranslations "${wxtranslations_dir}" *.mo)
    target_compile_definitions(TreeSheets PRIVATE TREESHEETS_EMBED_WXTRANSLATIONS)
endif()

# With wxGTK 3, text is drawn with Pango directly where possible, to reuse the layouts of
# strings drawn before (see TextLayoutCache in src/wxtools.h). Optional: without the GTK 3
# development files, text is drawn through wx instead.
if(LINUX OR BSD)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(GTK3 QUIET IMPORTED_TARGET gtk+-3.0)
        if(GTK3_FOUND)
            target_link_libraries(TreeSheets PRIVATE PkgConfig::GTK3)
            target_compile_definitions(TreeSheets PRIVATE TREESHEETS_USE_PANGO)
        endif()
    endif()
endif()

if(MSVC)
    target_sources(TreeSheets PRIVATE src/stdafx.cpp)
    # Disable warnings with Microsoft Visual C++ compiler
    target_compile_options(TreeSheets PRIVATE
        /w34189  # Set warning 4189 (initialized but not referenced) to warning level 3
        /wd4244  # Disable warning 4244 (conversion from int to float)
        /wd4355  # Disable warning 4355 ('this' used in base initializer list)
        /wd4996  # Disable warning 4996 (deprecated functions like strncpy)
    )
endif()

if(ENABLE_CLANG_TIDY)
    set_target_properties(TreeSheets PROPERTIES CXX_CLANG_TIDY "clang-tidy")
endif()

# Suppressions for leaks reported in system libraries: platform/linux/lsan.supp
if(ENABLE_ASAN)
    if(MSVC)
        target_compile_options(TreeSheets PRIVATE /fsanitize=address)
    else()
        target_compile_options(TreeSheets PRIVATE -fsanitize=address -fno-omit-frame-pointer)
        target_link_options(TreeSheets PRIVATE -fsanitize=address)
    endif()
endif()

if(APPLE)
    target_sources(TreeSheets PRIVATE src/macos.mm)
    set_target_properties(TreeSheets PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "${PROJECT_NAME}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Copyright © 2025 Wouter van Oortmerssen and Tobias Predel. All rights reserved."
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.strlen.TreeSheets"
        MACOSX_BUNDLE_ICON_FILE "App.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/osx/Info.plist"
    )
    target_link_libraries(TreeSheets PRIVATE "-framework AppKit")
elseif(WIN32)
    target_sources(TreeSheets PRIVATE platform/win/treesheets.rc)
    set_target_properties(TreeSheets PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(TreeSheets PRIVATE imm32)
    if(MSVC)
        target_link_options(TreeSheets PRIVATE /MANIFEST:NO)  # treesheets.rc includes one
    endif()
endif()

### Installation paths

if((LINUX OR BSD) AND NOT TREESHEETS_RELOCATABLE_INSTALLATION)
    include(GNUInstallDirs)

    set(TREESHEETS_BINDIR ${CMAKE_INSTALL_BINDIR})
    set(TREESHEETS_DOCDIR ${CMAKE_INSTALL_DOCDIR})
    set(TREESHEETS_FULL_DOCDIR ${CMAKE_INSTALL_FULL_DOCDIR})
    set(TREESHEETS_PKGDATADIR ${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME})
    set(TREESHEETS_FULL_PKGDATADIR ${CMAKE_INSTALL_FULL_DATADIR}/${PROJECT_NAME})

    # Convert relative to absolute paths because only absolute paths are looked up on Linux (and BSD)
    target_compile_definitions(TreeSheets PRIVATE
        "TREESHEETS_DOCDIR=\"${TREESHEETS_FULL_DOCDIR}\""
        "TREESHEETS_DATADIR=\"${TREESHEETS_FULL_PKGDATADIR}\""
    )

    # Adapt the AppStream metainfo to release version and date
    string(TIMESTAMP TREESHEETS_RELEASE_DATE "%Y-%m-%d")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/platform/linux/com.strlen.TreeSheets.metainfo.xml.in"
        "${CMAKE_CURRENT_BINARY_DIR}/com.strlen.TreeSheets.metainfo.xml"
        @ONLY
    )

    install(FILES platform/linux/com.strlen.TreeSheets.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES platform/linux/com.strlen.TreeSheets.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES platform/linux/com.strlen.TreeSheets.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/com.strlen.TreeSheets.metainfo.xml" DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
elseif(APPLE)
    # Paths must be relative to use with CPack
    set(TREESHEETS_BINDIR .)
    set(TREESHEETS_DOCDIR TreeSheets.app/Contents/Resources)
    set(TREESHEETS_PKGDATADIR TreeSheets.app/Contents/Resources)
else()
    set(TREESHEETS_BINDIR .)
    set(TREESHEETS_DOCDIR .)
    set(TREESHEETS_PKGDATADIR .)
endif()


### Optional features

if(ENABLE_LOBSTER)
    include(cmake/Lobster.cmake)
endif()

if(ENABLE_WXPDFDOC)
    include(cmake/WxPdfDoc.cmake)
endif()

### Installation

install(TARGETS TreeSheets DESTINATION ${TREESHEETS_BINDIR})
install(DIRECTORY TS/docs DESTINATION ${TREESHEETS_DOCDIR})
file(GLOB treesheets_readme_files "TS/readme*.html")
install(FILES ${treesheets_readme_files} DESTINATION ${TREESHEETS_DOCDIR})
install(DIRECTORY TS/examples DESTINATION ${TREESHEETS_DOCDIR}
        PATTERN "tutorial*.cts" EXCLUDE PATTERN "operation-reference*.cts" EXCLUDE
        PATTERN "app-tutorial*.cts" EXCLUDE)
# The images themselves are compiled into the executable, only their licenses are installed
install(FILES TS/images/material/LICENSE.material DESTINATION ${TREESHEETS_DOCDIR}/images/material)
install(FILES TS/images/nuvola/author TS/images/nuvola/license.txt TS/images/nuvola/readme.txt
              TS/images/nuvola/thanks.to
        DESTINATION ${TREESHEETS_DOCDIR}/images/nuvola)

if(APPLE)
    install(FILES platform/osx/App.icns DESTINATION TreeSheets.app/Contents/Resources)
endif()

include(cmake/Localization.cmake)

### Packaging

include(cmake/Packaging.cmake)
