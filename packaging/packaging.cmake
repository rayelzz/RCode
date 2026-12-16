# What a package of ycode holds, and the Linux packages (CPack). Included from the root CMakeLists.txt.
#
#   macOS:   tools/package-macos.sh [--dmg]   (the .app bundle; hdiutil makes the disk image)
#   Windows: tools/package-windows.sh / .ps1  (cmake --install of the component below, then NSIS: packaging/windows/ycode.nsi)
#   Linux:   tools/package-linux.sh           (cpack: .deb, .rpm, .tar.gz)
#
# Only the "ycode" component is installed and packaged: the vendored libraries (CUI, libuv) have install rules of
# their own (headers, static libraries, CMake files) that must not end up in a package.

# 保留内部 ycode 构建目标。发行包用独立可执行文件名，允许与原应用并存。
if(WIN32)
    set_target_properties(ycode PROPERTIES OUTPUT_NAME "${RCODE_WIN_STEM}")
elseif(NOT APPLE)
    set_target_properties(ycode PROPERTIES OUTPUT_NAME_RELEASE rcode)
endif()

set(YC_PKG_ID com.rayelzz.rcode)   # the bundle id (Info.plist), the X11 WM_CLASS (main.c's app_id), the desktop file's name
set(YC_PKG_SUMMARY "A desktop console for the coding agents installed on this computer")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(YC_PKG_ARCH x64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
    set(YC_PKG_ARCH arm64)
else()
    set(YC_PKG_ARCH ${CMAKE_SYSTEM_PROCESSOR})
endif()

if(WIN32)
    configure_file(packaging/windows/identity.nsh.in rcode-windows-identity.nsh @ONLY)
    if(RCODE_BUILD_WINDOWS_REMOTE)
        install(FILES "${RCODE_WINDOWS_HELPER}" DESTINATION . COMPONENT ycode)
        install(FILES remote/licenses/Go.txt remote/licenses/Go-Winio.txt remote/licenses/Go-x-sys.txt
            remote/licenses/Gorilla-WebSocket.txt remote/licenses/go-qrcode.txt
            DESTINATION remote-licenses COMPONENT ycode)
        foreach(_extra IN LISTS RCODE_WINDOWS_REMOTE_BUNDLE_FILES)
            install(FILES "${_extra}" DESTINATION . COMPONENT ycode)
        endforeach()
    endif()
    # one folder: rcode.exe, the C runtime next to it (app-local, no VC++ redistributable to install), the license files
    install(TARGETS ycode RUNTIME DESTINATION . COMPONENT ycode)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT ycode)
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)   # the UCRT is part of Windows 10, the minimum
    include(InstallRequiredSystemLibraries)
    if(RCODE_HAS_WEBVIEW2)
        install(FILES "${RCODE_WEBVIEW2_LOADER}" DESTINATION . COMPONENT ycode)
        install(FILES "${RCODE_WEBVIEW2_SDK}/LICENSE.txt" DESTINATION . RENAME LICENSE-WebView2.txt COMPONENT ycode)
    endif()
    install(FILES ${CMAKE_SOURCE_DIR}/NOTICE DESTINATION . RENAME NOTICE.txt COMPONENT ycode)
    install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION . RENAME LICENSE.txt COMPONENT ycode)
    install(FILES ${CMAKE_SOURCE_DIR}/THIRD-PARTY-LICENSES.txt DESTINATION . COMPONENT ycode)
elseif(APPLE)
    # the .app is the package (tools/package-macos.sh); nothing to install. Its license files are in
    # Contents/Resources (the root CMakeLists.txt)
else()
    include(GNUInstallDirs)
    install(TARGETS ycode RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT ycode)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/linux/${YC_PKG_ID}.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT ycode)
    foreach(px 16 32 48 64 128 256 512)
        install(FILES ${CMAKE_SOURCE_DIR}/packaging/icons/png/${px}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${px}x${px}/apps RENAME ${YC_PKG_ID}.png COMPONENT ycode)
    endforeach()
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/icons/source/rcode-icon.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME ${YC_PKG_ID}.svg COMPONENT ycode)
    install(FILES ${CMAKE_SOURCE_DIR}/NOTICE ${CMAKE_SOURCE_DIR}/LICENSE ${CMAKE_SOURCE_DIR}/THIRD-PARTY-LICENSES.txt
            DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/rcode COMPONENT ycode)

    set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};ycode;ycode;/")   # only the ycode component, as one package
    set(CPACK_GENERATOR "DEB;RPM;TGZ")
    set(CPACK_PACKAGE_NAME rcode)
    set(CPACK_PACKAGE_VENDOR RCode)
    set(YCODE_PKG_MAINTAINER "RCode" CACHE STRING "Linux packages: the Maintainer / Packager field (\"Name <email>\")")
    set(CPACK_PACKAGE_CONTACT ${YCODE_PKG_MAINTAINER})
    set(CPACK_PACKAGE_VERSION ${YCODE_VERSION_PKG})   # 0.3.0~beta.1: a preview before its release
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY ${YC_PKG_SUMMARY})
    set(CPACK_PACKAGE_DESCRIPTION "RCode drives the agent CLIs already installed here (Claude Code, Codex and any ACP agent) and shows their threads, diffs, files, terminals, git worktrees and checkpoints.")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY rcode)
    set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
    set(CPACK_PACKAGE_FILE_NAME rcode-${YCODE_VERSION_FULL}-linux-${YC_PKG_ARCH})   # the .tar.gz
    set(CPACK_STRIP_FILES ON)

    # .deb: named the Debian way (rcode_0.2.0_amd64.deb). Its dependencies are written out (the build image has
    # no dpkg-shlibdeps): glibc 2.28 is the floor (CLAUDE.md, libuv's tier 1), libX11 is linked, libGL is opened
    # with dlopen (CUI falls back to its software renderer without it), git and fc-match are run as programs.
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    if(YC_PKG_ARCH STREQUAL "x64")
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE amd64)
    else()
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE ${YC_PKG_ARCH})
    endif()
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.28), libx11-6")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libgl1, git, fontconfig")
    set(CPACK_DEBIAN_PACKAGE_SECTION devel)
    set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)

    # .rpm: rpmbuild finds the libraries it links (libc, libX11) and requires them; git, fc-match and libGL are
    # optional (rpm 4.14 of the build image drops weak dependencies, so they are not listed)
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(YCODE_PKG_LICENSE "Apache-2.0" CACHE STRING "Linux packages: the License field of the .rpm")
    set(CPACK_RPM_PACKAGE_LICENSE ${YCODE_PKG_LICENSE})
    set(CPACK_RPM_PACKAGE_GROUP "Development/Tools")
    set(CPACK_RPM_PACKAGE_AUTOREQ ON)
    set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}")
    set(CPACK_RPM_PACKAGE_RELOCATABLE OFF)
    set(CPACK_RPM_SPEC_MORE_DEFINE "%define _build_id_links none")   # no /usr/lib/.build-id links to clash with others
    # folders the filesystem package (and hicolor-icon-theme) own: an rpm must not claim them too
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
        /usr/share/applications /usr/share/icons /usr/share/icons/hicolor /usr/share/doc
        /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps)
    foreach(px 16 32 48 64 128 256 512)
        list(APPEND CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
             /usr/share/icons/hicolor/${px}x${px} /usr/share/icons/hicolor/${px}x${px}/apps)
    endforeach()
    include(CPack)
endif()
