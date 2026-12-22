option(RCODE_BUILD_WINDOWS_REMOTE "Build the bundled Windows desktop/mobile/SSH helper" OFF)
set(RCODE_WINDOWS_REMOTE_BUNDLE "$ENV{RCODE_WINDOWS_REMOTE_BUNDLE}" CACHE PATH "Trusted same-version DEV deployment materials")
if(RCODE_BUILD_WINDOWS_REMOTE)
    find_program(RCODE_GO go)
    if(NOT RCODE_GO)
        message(FATAL_ERROR "Go 1.25+ is needed to build the Windows remote helper")
    endif()
    set(_ld "-s -w -X main.channel=${RCODE_CHANNEL} -X main.version=${RCODE_VERSION_FULL}")
    if(RCODE_WINDOWS_REMOTE_BUNDLE)
        set(_manifest "${RCODE_WINDOWS_REMOTE_BUNDLE}/manifest.json")
        if(NOT RCODE_CHANNEL STREQUAL "dev" OR NOT EXISTS "${_manifest}" OR
           NOT EXISTS "${RCODE_WINDOWS_REMOTE_BUNDLE}/manifest.sig" OR NOT EXISTS "${RCODE_WINDOWS_REMOTE_BUNDLE}/public-key.txt")
            message(FATAL_ERROR "The optional DEV remote installation set must include a manifest, signature and public key")
        endif()
        file(READ "${_manifest}" _remote_meta)
        file(READ "${RCODE_WINDOWS_REMOTE_BUNDLE}/public-key.txt" _public LIMIT 128)
        string(STRIP "${_public}" _public)
        string(REGEX MATCH "\"revision\"[ \t]*:[ \t]*\"([0-9a-f]+)\"" _have "${_remote_meta}")
        set(_revision "${CMAKE_MATCH_1}")
        string(REGEX MATCH "\"version\"[ \t]*:[ \t]*\"([^\"]+)\"" _have "${_remote_meta}")
        set(_remote_version "${CMAKE_MATCH_1}")
        string(REGEX MATCH "\"channel\"[ \t]*:[ \t]*\"([^\"]+)\"" _have "${_remote_meta}")
        set(_remote_channel "${CMAKE_MATCH_1}")
        string(LENGTH "${_public}" _key_len)
        string(LENGTH "${_revision}" _rev_len)
        if(NOT _key_len EQUAL 44 OR NOT _rev_len EQUAL 16 OR
           NOT _public MATCHES "^[A-Za-z0-9+/]+=$" OR
           NOT _remote_version STREQUAL RCODE_VERSION_FULL OR NOT _remote_channel STREQUAL "dev")
            message(FATAL_ERROR "The optional DEV remote installation set does not match this build")
        endif()
        string(APPEND _ld " -X main.publicKey=${_public} -X main.revision=${_revision}")
        set(RCODE_WINDOWS_REMOTE_BUNDLE_FILES "${_manifest}" "${RCODE_WINDOWS_REMOTE_BUNDLE}/manifest.sig")
        foreach(_platform darwin-arm64 linux-amd64 linux-arm64)
            if(EXISTS "${RCODE_WINDOWS_REMOTE_BUNDLE}/${_platform}.tar.gz")
                list(APPEND RCODE_WINDOWS_REMOTE_BUNDLE_FILES "${RCODE_WINDOWS_REMOTE_BUNDLE}/${_platform}.tar.gz")
            endif()
        endforeach()
    endif()
    file(GLOB_RECURSE _remote_inputs CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/remote/*.go" "${CMAKE_SOURCE_DIR}/remote/go.*" "${CMAKE_SOURCE_DIR}/remote/web/*")
    set(RCODE_WINDOWS_HELPER "${CMAKE_CURRENT_BINARY_DIR}/windows-remote/rcode-remote.exe")
    add_custom_command(OUTPUT "${RCODE_WINDOWS_HELPER}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/windows-remote"
        COMMAND "${CMAKE_COMMAND}" -E env GOOS=windows GOARCH=amd64 CGO_ENABLED=0 "${RCODE_GO}"
                build -mod=readonly -trimpath "-ldflags=${_ld}" -o "${RCODE_WINDOWS_HELPER}" .
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/remote"
        DEPENDS ${_remote_inputs} ${RCODE_WINDOWS_REMOTE_BUNDLE_FILES}
        VERBATIM)
    add_custom_target(rcode-windows-remote DEPENDS "${RCODE_WINDOWS_HELPER}")
    add_dependencies(rcode rcode-windows-remote)
    add_custom_command(TARGET rcode POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${RCODE_WINDOWS_HELPER}" "$<TARGET_FILE_DIR:rcode>/rcode-remote.exe")
endif()
