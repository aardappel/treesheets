# CPack pre-build script: sign the staged app bundle, so that it and its resources are sealed. Without
# a valid signature, Gatekeeper reports a downloaded app on Apple Silicon as damaged. The signature is
# ad hoc, or that of the Developer ID in the environment variable MACOS_SIGN_IDENTITY, with what
# Apple's notarization needs.

file(GLOB apps LIST_DIRECTORIES true "${CPACK_TEMPORARY_INSTALL_DIRECTORY}/*.app")
if(NOT apps)
    message(FATAL_ERROR "No app bundle to sign in ${CPACK_TEMPORARY_INSTALL_DIRECTORY}")
endif()
set(sign --sign -)
if(NOT "$ENV{MACOS_SIGN_IDENTITY}" STREQUAL "")
    set(sign --sign "$ENV{MACOS_SIGN_IDENTITY}" --timestamp --options runtime
        --entitlements "${CMAKE_CURRENT_LIST_DIR}/../platform/osx/TreeSheets.entitlements")
endif()
foreach(app IN LISTS apps)
    execute_process(COMMAND codesign --force ${sign} "${app}" COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND codesign --verify --strict --verbose=2 "${app}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
