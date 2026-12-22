cmake_minimum_required(VERSION 3.16)
project(rcode VERSION 0.1.1 LANGUAGES C)
# 已有构建目录首次重新配置时沿用原来的构建选项。显式传入的新选项优先。
foreach(option_name ASAN MACOS_BUNDLE FUZZ X11_WAKE)
    if(DEFINED YCODE_${option_name} AND NOT DEFINED RCODE_${option_name})
        set(RCODE_${option_name} "${YCODE_${option_name}}" CACHE BOOL "RCode ${option_name}")
    endif()
endforeach()
option(RCODE_HOST_ONLY "只构建无界面的 RCode 远程主机" OFF)
option(RCODE_ASAN "Build with AddressSanitizer and UBSan" OFF)
include(packaging/channel.cmake)
# a preview's suffix ("beta.1": 0.3.0-beta.1), "" for a release; tools/version.sh reads both
set(RCODE_PRERELEASE "")
if(RCODE_PRERELEASE)
    set(RCODE_VERSION_FULL "${PROJECT_VERSION}-${RCODE_PRERELEASE}")
    set(RCODE_VERSION_PKG "${PROJECT_VERSION}~${RCODE_PRERELEASE}")
else()
    set(RCODE_VERSION_FULL "${PROJECT_VERSION}")
    set(RCODE_VERSION_PKG "${PROJECT_VERSION}")
endif()
if(MSVC)
    add_compile_options(/utf-8)   # sources are UTF-8; without it MSVC reads them in the system's code page (GBK here)
endif()
if(APPLE)
    enable_language(OBJC)
    if(NOT RCODE_HOST_ONLY AND CMAKE_C_COMPILER_ID STREQUAL "AppleClang")
        # 保留调试可读性，发行包跨模块合并重复实现。
        add_compile_options($<$<CONFIG:Release>:-Oz> $<$<CONFIG:Release>:-flto>)
        add_link_options($<$<CONFIG:Release>:-flto>)
    endif()
elseif(RCODE_HOST_ONLY AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # 远程主机不带界面，按需保留静态库中实际用到的代码，调试构建仍保留符号。
    add_compile_options($<$<CONFIG:Release>:-Os> $<$<CONFIG:Release>:-ffunction-sections> $<$<CONFIG:Release>:-fdata-sections>)
    add_link_options($<$<CONFIG:Release>:-Wl,--gc-sections> $<$<CONFIG:Release>:-s>)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# CUI (vendored and changed in place under third_party/cui; see its README.rcode.md)
set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# macOS draws with Metal (OpenGL is deprecated there and its driver holds ~60 MB more);
# CUI falls back to OpenGL, then software, when Metal is unavailable
if(APPLE)
    set(CUI_METAL ON CACHE BOOL "" FORCE)
endif()
if(NOT RCODE_HOST_ONLY)
    add_subdirectory(third_party/cui EXCLUDE_FROM_ALL)
endif()

# libuv: its own target, built as C11 by its own CMake
set(LIBUV_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(LIBUV_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LIBUV_BUILD_BENCH OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/libuv EXCLUDE_FROM_ALL)

add_library(yyjson STATIC third_party/yyjson/src/yyjson.c)
target_include_directories(yyjson PUBLIC third_party/yyjson/src)


# zstd, decompression only (third_party/zstd/README.rcode.md): Codex's compressed session files for the usage statistics
add_library(rcode_zstd STATIC third_party/zstd/zstddeclib.c)
target_include_directories(rcode_zstd PUBLIC third_party/zstd)
set_target_properties(rcode_zstd PROPERTIES C_STANDARD 99)
if(MSVC)
    target_compile_options(rcode_zstd PRIVATE /w)
else()
    target_compile_options(rcode_zstd PRIVATE -w)
endif()
# Monocypher (third_party/monocypher/README.rcode.md): Ed25519 and BLAKE2b, to check the update manifests' signatures
add_library(rcode_monocypher STATIC third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c)
target_include_directories(rcode_monocypher PUBLIC third_party/monocypher)
set_target_properties(rcode_monocypher PROPERTIES C_STANDARD 99)
if(MSVC)
    target_compile_options(rcode_monocypher PRIVATE /w)
else()
    target_compile_options(rcode_monocypher PRIVATE -w)
endif()

if(APPLE)
    # 使用系统的 SQLite，工作台、工具箱和单测链接同一份。
    add_library(rcode_sqlite INTERFACE)
    target_link_libraries(rcode_sqlite INTERFACE sqlite3)
else()
    add_library(rcode_sqlite STATIC third_party/sqlite/sqlite3.c)
    target_include_directories(rcode_sqlite PUBLIC third_party/sqlite)
    target_compile_definitions(rcode_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_DEFAULT_WAL_SYNCHRONOUS=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_ENABLE_FTS5)
endif()

# ---- rcode's own code, one list per layer of src/ (CLAUDE.md, 目录) ----
# A layer includes only the layers below it: tools/check-deps.sh checks that (tests/run.sh runs it).

# base: owned strings, buffers, paths, the data directory
set(YC_BASE src/base/channel.c src/base/util.c src/base/cmdshim.c src/base/hist.c src/base/envfile.c src/base/pb.c src/base/sha256.c src/base/version.c)
# proto: the messages between the core and the UI, their queues, the client's link to a core
set(YC_PROTO src/proto/msg.c src/proto/wire.c src/proto/items.c src/proto/forge.c src/proto/route.c)
# text, syntax: pure libraries (no threads, no files), used from any thread; the core needs some too
set(YC_TEXT_CORE src/text/rx.c src/text/regex.c src/text/searchmatch.c src/text/linediff.c src/text/ignorepat.c src/text/cron.c src/text/conflict.c src/text/csv.c src/text/gitpath.c)
set(YC_TEXT_UI src/text/text.c src/text/history.c src/text/indent.c src/text/bookmarks.c src/text/fuzzy.c)
set(YC_SYNTAX_CORE src/syntax/lang_table.c src/syntax/lang.c src/syntax/langfile.c src/syntax/lexer.c src/syntax/definition.c src/syntax/lint.c src/syntax/lint_config.c src/syntax/lint_code.c src/syntax/lint_refs.c src/syntax/suggest.c src/syntax/editing.c src/syntax/symbols.c src/syntax/scopes.c)
set(YC_SYNTAX_UI src/syntax/highlighter.c)
# diagram: Mermaid's diagrams parsed and laid out into scenes, a pure library the UI draws from
set(YC_DIAGRAM src/diagram/mindmap.c src/diagram/scene.c src/diagram/dparse.c src/diagram/layered.c src/diagram/mermaid.c
    src/diagram/flowchart.c src/diagram/sequence.c src/diagram/class.c src/diagram/state.c src/diagram/er.c src/diagram/gantt.c
    src/diagram/pie.c src/diagram/journey.c src/diagram/timeline.c src/diagram/gitgraph.c)
# media: decoding pictures (Wuffs, inside libghostty-vt.a), a pure library the core and the UI both use
set(YC_MEDIA src/media/image.c src/media/pngwrite.c)
# os: all that differs per platform. The core's: commands, PTYs, the login shell's environment,
# the trash. The UI's: waking its thread, the system's fonts, mapped files.
set(YC_OS_CORE src/os/env.c src/os/proc.c src/os/curl.c src/os/trash_test.c)   # (daemon_*.c: both the core and the UI's link use it; perms_*.c: the core's probes, the UI's signature)
set(YC_OS_UI src/os/sysfont_lang.c)
if(WIN32)
    list(APPEND YC_OS_CORE src/os/win32.c src/os/proc_win.c src/os/pty_win.c src/os/product_win.c src/os/trash_win.c src/os/daemon_win.c src/os/selfupdate_win.c src/os/perms_other.c src/os/copy_win.c src/os/memzone.c src/os/memzone_win.c src/os/locale_win.c)
    list(APPEND YC_OS_UI src/os/wake_win.c src/os/sysfont_win.c src/os/filemap_win.c src/os/notify_win.c src/os/autostart_win.c src/os/menubar_other.c src/os/tray_win.c)
elseif(APPLE)
    list(APPEND YC_OS_CORE src/os/proc_posix.c src/os/pty_posix.c src/os/trash_mac.m src/os/daemon_posix.c src/os/selfupdate_posix.c src/os/perms_mac.c src/os/copy_posix.c src/os/memzone.c src/os/memzone_posix.c src/os/locale_mac.c)
    list(APPEND YC_OS_UI src/os/wake_mac.m src/os/sysfont_mac.c src/os/filemap_posix.c src/os/notify_mac.m src/os/winter_mac.m src/os/autostart_posix.c src/os/menubar_mac.m src/os/tray_mac.m)
else()
    list(APPEND YC_OS_CORE src/os/proc_posix.c src/os/pty_posix.c src/os/trash_posix.c src/os/daemon_posix.c src/os/selfupdate_posix.c src/os/perms_other.c src/os/copy_posix.c src/os/memzone.c src/os/memzone_posix.c src/os/locale_posix.c)
    if(CUI_PLATFORM STREQUAL "x11" OR NOT CUI_PLATFORM OR CUI_PLATFORM STREQUAL "auto")
        list(APPEND YC_OS_UI src/os/wake_x11.c src/os/sysfont_fc.c src/os/filemap_posix.c src/os/notify_other.c src/os/autostart_posix.c src/os/menubar_other.c src/os/tray_other.c)
        set(RCODE_X11_WAKE ON)
    else()
        list(APPEND YC_OS_UI src/os/wake_other.c src/os/sysfont_fc.c src/os/filemap_posix.c src/os/notify_other.c src/os/autostart_posix.c src/os/menubar_other.c src/os/tray_other.c)
    endif()
endif()
# 工作台与托盘内嵌打包时的同一套图标，换图后增量构建也会更新。
function(rcode_icon name path)
    set(asset "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/${path}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${asset}")
    file(READ "${asset}" hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," arr "${hex}")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${name}.c" CONTENT
        "#include <stddef.h>\nconst unsigned char yc_${name}[] = {${arr}};\nconst size_t yc_${name}_size = sizeof yc_${name};\n")
endfunction()
if(WIN32)   # the toolbox comes with RCode there: its commands and menus. On macOS it is a plugin (src/toolbox)
    rcode_icon(toolbox_plugin ../windows/toolbox.json)
endif()

# core: the server side, on the core thread and its pool (never CUI)
if(WIN32)
    set(YC_TOOLBOX src/core/toolbox_win.c ${CMAKE_BINARY_DIR}/toolbox_plugin.c)
else()
    set(YC_TOOLBOX src/core/toolbox_none.c)
endif()
if(WIN32)
    include(packaging/windows/webview2.cmake)
endif()
include(packaging/visual.cmake)
set(YC_CORE
    ${YC_VISUAL}
    ${YC_TOOLBOX}
    src/core/core.c src/core/clients.c src/core/state.c src/core/projsum.c src/core/store.c src/core/sched.c src/core/res.c src/core/settings.c
    src/core/remote/access.c src/core/remote/preferences.c src/core/remote/requests.c src/core/remote/conversation.c
    src/core/agent/agents.c src/core/agent/catalog.c src/core/agent/acp.c src/core/agent/jsonl.c src/core/agent/import.c src/core/agent/import_scan.c src/core/agent/fork.c src/core/agent/handoff.c src/core/agent/handoff_send.c src/core/agent/roles.c src/core/agent/roles_json.c src/core/agent/skills.c src/core/agent/skillmd.c src/core/agent/skillinstall.c src/core/agent/skillsoff.c src/core/agent/accounts.c src/core/agent/providers.c src/core/agent/modellist.c src/core/agent/modelmeta.c src/core/agent/modelmeta_state.c src/core/agent/login.c src/core/agent/tooldetail.c src/core/agent/textjob.c src/core/agent/textparse.c src/core/agent/translate.c src/core/agent/sendtr.c src/core/agent/provider_ask.c
    src/core/usage/uparse.c src/core/usage/udb.c src/core/usage/uindex.c src/core/usage/uquery.c src/core/usage/qparse.c src/core/usage/quota.c src/core/usage/qcli.c src/core/usage/qsign.c
    src/core/mcp/http.c src/core/mcp/mcp.c src/core/mcp/mcplib.c src/core/mcp/mcpstate.c src/core/mcp/mcptest.c src/core/mcp/mcpoauth.c
    src/core/agent/drv_acp.c src/core/agent/drv_claude.c src/core/agent/drv_codex.c
    src/core/git/gitops.c src/core/git/gitrepos.c src/core/git/jobs.c src/core/git/worktree.c src/core/git/wtname.c src/core/git/history.c src/core/git/forge.c src/core/git/forgeparse.c src/core/git/storage.c
    src/core/bot/bot.c src/core/bot/botfiles.c src/core/bot/auto.c src/core/bot/memlines.c src/core/bot/memory.c
    src/core/fs/files.c src/core/fs/sidebar.c src/core/fs/watch.c src/core/fs/backup.c src/core/fs/themes.c src/core/fs/syntaxes.c src/core/fs/attach.c src/core/fs/search.c src/core/fs/format.c src/core/fs/formatters.c src/core/fs/checkers.c src/core/fs/refs.c src/core/fs/perms.c
    src/core/term/termhost.c src/core/term/runconfig.c
    src/core/plugin/plugdef.c src/core/plugin/paneldef.c src/core/plugin/store.c src/core/plugin/install.c src/core/plugin/market.c src/core/plugin/program.c src/core/plugin/progapi.c src/core/plugin/moved.c
    src/core/update/manifest.c src/core/update/update.c)
set(RCODE_CORE_SOURCES ${YC_BASE} ${YC_PROTO} ${YC_TEXT_CORE} ${YC_SYNTAX_CORE} ${YC_MEDIA} ${YC_OS_CORE} ${YC_CORE})
if(RCODE_HOST_ONLY)
    include(src/host/host.cmake)
    return()
endif()

# ui: the client, on the UI thread
rcode_icon(tray_template tray/template.rgba)
rcode_icon(tray_color tray/color.rgba)
rcode_icon(logo_png png/256.png)
if(APPLE)
    rcode_icon(wall_light wallpapers/light.svg.zst)   # made from the .svg beside it (zstd --ultra -22; the unit tests compare them)
    rcode_icon(wall_dark wallpapers/dark.svg.zst)
else()
    rcode_icon(wall_light wallpapers/light.jpg)
    rcode_icon(wall_dark wallpapers/dark.jpg)
endif()
# 玻璃图标沿用托盘图标的内嵌方式，常规构建不需要前端工具。
set(glass_asset "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/project-glass.alpha.zst")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glass_asset}")
file(READ "${glass_asset}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," arr "${hex}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/project_glass_data.c" CONTENT
    "#include <stddef.h>\nconst unsigned char yc_glass_alpha[] = {${arr}};\nconst size_t yc_glass_size = sizeof yc_glass_alpha;\n")
set(YC_MESSAGES src/ui/lang/tr_table.c)
if(APPLE AND CMAKE_BUILD_TYPE STREQUAL "Release")
    set(YC_MESSAGES "${CMAKE_CURRENT_BINARY_DIR}/tr_packed.c")
    file(GLOB_RECURSE YC_FTL CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/ui/lang/locales/*.ftl")
    add_custom_command(OUTPUT "${YC_MESSAGES}"
        COMMAND python3 "${CMAKE_SOURCE_DIR}/tools/gen-i18n.py" --packed "${YC_MESSAGES}"
        DEPENDS tools/gen-i18n.py ${YC_FTL} VERBATIM)
    add_custom_target(rcode_messages DEPENDS "${YC_MESSAGES}")
endif()
set(YC_UI
    src/media/wallpaper.c src/ui/views/wallpaper.c src/ui/views/tile_photo.c ${CMAKE_CURRENT_BINARY_DIR}/wall_light.c ${CMAKE_CURRENT_BINARY_DIR}/wall_dark.c
    ${CMAKE_CURRENT_BINARY_DIR}/logo_png.c
    src/ui/views/workbench.c src/ui/look/bench_style.c src/ui/editor/outline.c
    src/ui/views/thread_agents.c
    src/ui/views/git_tree.c
    src/ui/views/html_reply.c
    src/ui/remote.c
    src/proto/link.c src/ui/link_socket.c   # the link's dispatch: it names both kinds (the core's in process, the UI's socket), so only the app has it
    src/ui/main.c src/ui/model.c src/ui/res.c src/ui/actions.c src/ui/session.c src/ui/keys.c src/ui/view.c src/ui/settings.c
    src/ui/lang/tr.c src/ui/lang/pack.c src/ui/lang/userlang.c ${YC_MESSAGES}
    src/ui/kit/kit.c src/ui/kit/widgets.c src/ui/kit/controls.c src/ui/kit/charts.c src/ui/kit/press.c src/ui/kit/tilefx.c src/ui/kit/tile.c src/ui/kit/loaders.c
    src/ui/kit/project_glass.c ${CMAKE_CURRENT_BINARY_DIR}/project_glass_data.c
    src/ui/look/theme.c src/ui/look/themes_builtin.c src/ui/look/theme_pairs.c src/ui/look/look.c src/ui/look/motion.c src/ui/winter.c src/ui/look/winter.c src/ui/look/icons.c src/ui/look/stroke.c src/ui/look/brandfill.c src/ui/look/brandicons_table.c
    src/ui/look/fileicons.c src/ui/look/filekinds_table.c src/ui/look/fonts.c src/ui/look/fontface.c src/ui/look/fontlist.c
    src/ui/look/textfit.c src/ui/look/syncolor.c src/ui/look/thumbs.c src/ui/look/pictures.c
    src/ui/views/chrome.c src/ui/views/dock.c src/ui/views/dock_card.c src/ui/views/sidebar.c src/ui/views/threadlist.c src/ui/views/bots.c src/ui/views/botmemory.c src/ui/views/botpage.c src/ui/views/history.c src/ui/views/forge.c src/ui/views/storageview.c src/ui/views/usageview.c src/ui/views/roles.c src/ui/views/skillsview.c src/ui/views/pluginview.c src/ui/views/panelview.c src/ui/views/pluginmenu.c src/ui/views/draftin.c src/ui/views/keyrecord.c src/ui/look/iconnames_table.c src/ui/views/mcpview.c src/ui/look/userthemes.c src/ui/look/usersyntax.c src/ui/views/workspace.c src/ui/layout/workbench.c src/ui/layout/section_order.c src/ui/layout/split.c src/ui/layout/stack.c src/ui/views/tabs.c src/ui/views/panes.c src/ui/views/chat.c src/ui/views/chat_images.c src/ui/views/chat_fork.c src/ui/views/translate.c src/ui/views/update.c src/ui/views/msgcard.c src/ui/views/msgcard_data.c
    src/ui/views/codeblock.c src/ui/views/toolview.c src/ui/views/chat_work.c src/ui/views/chat_handoff.c src/ui/views/question.c src/ui/views/composer.c src/ui/views/composer_reply.c src/ui/views/composer_picker.c src/ui/views/files.c src/ui/views/sidebar_actions.c src/ui/views/gitview.c src/ui/views/annotate.c src/ui/views/importview.c
    src/ui/views/branches.c src/ui/views/searchview.c src/ui/views/picker.c src/ui/views/settingsview.c src/ui/views/theme_cards.c src/ui/views/providerview.c src/ui/views/permsview.c src/ui/views/diagram.c
    src/ui/editor/editor.c src/ui/editor/find.c src/ui/editor/fold.c src/ui/editor/park.c src/ui/editor/edmenu.c src/ui/editor/analysis.c src/ui/editor/complete.c src/ui/editor/suggest.c src/ui/editor/links.c src/ui/editor/typing.c src/ui/editor/blame.c src/ui/editor/docsync.c src/ui/editor/nav.c src/ui/editor/mdpreview.c
    src/ui/term/term.c src/ui/term/termpanel.c
    src/ui/tray/tray.c src/ui/tray/plugin_menu.c ${CMAKE_BINARY_DIR}/tray_template.c ${CMAKE_BINARY_DIR}/tray_color.c   # the resident process's tray (`rcode --core`)
    src/ui/test/selftest.c src/ui/test/sidebar_sort.c src/ui/test/plugin_program.c src/ui/test/winter.c src/ui/test/conversation_fork.c src/ui/test/bench.c)

# the core as built (tests/fuzz builds it again with the agent transport replaced), and the rest
set(RCODE_UI_SOURCES ${YC_TEXT_UI} ${YC_SYNTAX_UI} ${YC_DIAGRAM} ${YC_UI})
set(RCODE_PLATFORM_SOURCES ${YC_OS_UI})

# libghostty-vt: prebuilt static library, vendored by tools/build-libghostty-vt.sh
set(RCODE_GHOSTTY_LIB libghostty-vt.a)
if(WIN32)
    set(RCODE_GHOSTTY_PLAT windows-x64)
    set(RCODE_GHOSTTY_LIB ghostty-vt-static.lib)
elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    set(RCODE_GHOSTTY_PLAT macos-arm64)
elseif(APPLE)
    set(RCODE_GHOSTTY_PLAT macos-x64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(RCODE_GHOSTTY_PLAT linux-arm64)
else()
    set(RCODE_GHOSTTY_PLAT linux-x64)
endif()
add_library(ghostty_vt STATIC IMPORTED)
set_target_properties(ghostty_vt PROPERTIES
    IMPORTED_LOCATION ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libghostty-vt/lib/${RCODE_GHOSTTY_PLAT}/${RCODE_GHOSTTY_LIB}
    INTERFACE_INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libghostty-vt/include
    INTERFACE_COMPILE_DEFINITIONS GHOSTTY_STATIC)
if(WIN32)
    set_property(TARGET ghostty_vt PROPERTY INTERFACE_LINK_LIBRARIES ntdll)   # Zig's std on Windows calls ntdll (NtCreateFile, RtlWaitOnAddress...)
    if(MINGW)
        # ghostty-vt-static.lib is built for x86_64-windows-msvc (__chkstk); MinGW's libgcc provides the same x64 probe as ___chkstk_ms
        set_property(TARGET ghostty_vt PROPERTY INTERFACE_LINK_OPTIONS "-Wl,-u,___chkstk_ms" "-Wl,--defsym=__chkstk=___chkstk_ms")
    endif()
endif()

add_executable(rcode ${RCODE_CORE_SOURCES} ${RCODE_UI_SOURCES} ${RCODE_PLATFORM_SOURCES})
if(WIN32)
    target_sources(rcode PRIVATE packaging/windows/rcode.rc)   # its icon (and on MinGW, rcode.manifest)
    if(MSVC)
        target_sources(rcode PRIVATE packaging/windows/rcode.manifest)   # UTF-8 as its code page
    else()
        set_source_files_properties(packaging/windows/rcode.rc PROPERTIES
            COMPILE_DEFINITIONS RCODE_EMBED_MANIFEST
            OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/rcode.manifest")
    endif()
endif()
set_target_properties(rcode PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(rcode PRIVATE src third_party/wuffs third_party/cui/third_party)   # (stb_image_write: media/pngwrite.c)
target_compile_definitions(rcode PRIVATE RCODE_VERSION_TEXT="${RCODE_VERSION_FULL}")
target_link_libraries(rcode PRIVATE cui::cui uv_a yyjson rcode_sqlite rcode_zstd rcode_monocypher ghostty_vt)
if(APPLE)
    # 紧凑的 Objective-C 调用桩为图片裁剪留出空间，保持桌面应用在 6 MB 以内。
    target_link_options(rcode PRIVATE "$<$<CONFIG:Release>:-Wl,-objc_stubs_small>")
    rcode_visual_asset(yc_visual_host remote/web/visual.js)
    target_sources(rcode PRIVATE src/os/wallpaper_mac.m src/os/shortcut_mac.m)
    set_source_files_properties(src/os/shortcut_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(rcode PRIVATE "-framework Carbon")
    set_source_files_properties(src/os/wallpaper_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(rcode PRIVATE "-framework ImageIO")
    target_sources(rcode PRIVATE src/os/html_view_mac.m "${CMAKE_CURRENT_BINARY_DIR}/yc_visual_host.c")
    set_source_files_properties(src/os/html_view_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    set_source_files_properties(src/ui/views/html_reply.c PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/cui/src")
    set_source_files_properties(src/os/tray_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")   # its menus built again and again: ARC frees them
    set_source_files_properties(src/os/menubar_mac.m src/os/winter_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")   # (its menus built again too)
endif()
if(WIN32 AND RCODE_HAS_WEBVIEW2)
    rcode_visual_asset(yc_visual_host remote/web/visual.js)
    target_sources(rcode PRIVATE src/os/html_view_win.c "${CMAKE_CURRENT_BINARY_DIR}/yc_visual_host.c")
    target_compile_definitions(rcode PRIVATE RCODE_WEBVIEW2)
    target_include_directories(rcode SYSTEM PRIVATE "${RCODE_WEBVIEW2_INCLUDE}")
    if(MINGW)
        target_include_directories(rcode PRIVATE src/os/win32_sdk)
    endif()
    target_link_libraries(rcode PRIVATE ole32 shlwapi)
    set_source_files_properties(src/ui/views/html_reply.c PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/cui/src")
    add_custom_command(TARGET rcode POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different
         "${RCODE_WEBVIEW2_LOADER}" "$<TARGET_FILE_DIR:rcode>/WebView2Loader.dll")
endif()
if(MSVC)   # no console window when started from Explorer or at login; main() kept. Output a parent redirects still comes
    target_link_options(rcode PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
elseif(MINGW)
    # no console window (-mwindows is set by cui_app_target); avoid depending on MinGW runtime DLLs (libgcc, libwinpthread)
    target_link_options(rcode PRIVATE -static-libgcc)
endif()

if(APPLE)
    target_link_libraries(rcode PRIVATE "-framework WebKit" "-framework Network" "-framework Cocoa" "-framework CoreText" "-framework UserNotifications" "-framework Security" "-framework ApplicationServices")
elseif(UNIX)
    target_link_libraries(rcode PRIVATE util)   # forkpty
    if(RCODE_X11_WAKE)
        find_package(X11 REQUIRED)
        target_link_libraries(rcode PRIVATE X11::X11)
        target_compile_definitions(rcode PRIVATE RCODE_X11_WAKE)
    endif()
elseif(WIN32)
    target_sources(rcode PRIVATE src/os/desktop_win.c src/ui/views/windows_tools.c src/ui/views/toolbox.c src/ui/tray/tool_menu.c)
    target_link_libraries(rcode PRIVATE ole32 oleaut32 msimg32)
    target_link_libraries(rcode PRIVATE shell32 user32 gdi32 advapi32)   # trash_win.c: the Recycle Bin, Explorer; tray_win.c, autostart_win.c
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(rcode PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()
cui_app_target(rcode)
option(RCODE_TOOLBOX "构建 macOS 工具箱插件（src/toolbox），应用包里不带它" ON)
if(APPLE AND RCODE_TOOLBOX)
    add_subdirectory(src/toolbox)
endif()

option(RCODE_MACOS_BUNDLE "macOS 构建桌面应用包" OFF)
if(APPLE AND RCODE_MACOS_BUNDLE)
    set(RCODE_VERSION ${PROJECT_VERSION})
    set(RCODE_MIN_MACOS 13.0)
    configure_file(native/macos/LICENSE "${CMAKE_CURRENT_BINARY_DIR}/RayType-AGPL-3.0.txt" COPYONLY)
    target_sources(rcode PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/RayType-AGPL-3.0.txt")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/RayType-AGPL-3.0.txt" PROPERTIES MACOSX_PACKAGE_LOCATION Resources HEADER_FILE_ONLY ON)
    configure_file(packaging/macos/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
    set_target_properties(rcode PROPERTIES OUTPUT_NAME "${RCODE_APP_NAME}" MACOSX_BUNDLE TRUE MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
    # 复用旧的构建目录时，以前的助手程序不能带入新包。
    add_custom_target(rcode_bundle ALL
        COMMAND "${CMAKE_COMMAND}" -E remove_directory "$<TARGET_BUNDLE_DIR:rcode>/Contents/Helpers"
        COMMAND "$<$<CONFIG:Release>:xcrun;strip;-S;-x;$<TARGET_FILE:rcode>>"
        COMMAND /bin/bash "${CMAKE_SOURCE_DIR}/tools/sign-local-macos.sh" "$<TARGET_BUNDLE_DIR:rcode>"
        DEPENDS rcode VERBATIM COMMAND_EXPAND_LISTS)
    # the app's icon (packaging/icons/README.md), into Contents/Resources
    target_sources(rcode PRIVATE packaging/icons/macos/AppIcon.icns)
    set_source_files_properties(packaging/icons/macos/AppIcon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    # the license files (Apache-2.0 asks for its text and NOTICE with every copy; the others for theirs)
    set(YC_LICENSE_FILES LICENSE NOTICE THIRD-PARTY-LICENSES.txt)
    target_sources(rcode PRIVATE ${YC_LICENSE_FILES})
    set_source_files_properties(${YC_LICENSE_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources HEADER_FILE_ONLY ON)
endif()

# installing and packaging (Windows, Linux; the macOS .app is above)
if(WIN32)
    include(packaging/windows/remote.cmake)
endif()
include(packaging/packaging.cmake)

if(RCODE_ASAN)
    target_compile_options(rcode PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(rcode PRIVATE -fsanitize=address,undefined)
endif()

# unit tests of core parts (tests/run.sh runs them)
file(GLOB RCODE_UNIT_TESTS CONFIGURE_DEPENDS tests/unit/*.c)
# running commands (test_proc.c): the runner, without the rest of the core
if(WIN32)
    set(YC_UNIT_OS src/os/env.c src/os/proc.c src/os/product_win.c src/os/proc_win.c src/os/win32.c src/core/sched.c src/os/memzone.c src/os/memzone_win.c)
else()
    set(YC_UNIT_OS src/os/env.c src/os/proc.c src/os/proc_posix.c src/os/pty_posix.c src/core/sched.c src/os/memzone.c src/os/memzone_posix.c)
endif()
add_executable(rcode_unit ${RCODE_UNIT_TESTS} ${YC_VISUAL_SOURCE}
               ${CMAKE_CURRENT_BINARY_DIR}/logo_png.c
               ${YC_BASE} ${YC_PROTO} ${YC_TEXT_CORE} ${YC_TEXT_UI} ${YC_SYNTAX_CORE} ${YC_SYNTAX_UI} ${YC_MEDIA} ${YC_DIAGRAM}
               src/core/store.c src/core/git/gitops.c src/core/fs/formatters.c src/core/fs/refs.c src/core/term/runconfig.c src/core/agent/import.c src/core/agent/tooldetail.c src/core/agent/handoff.c src/core/agent/textparse.c src/core/agent/roles_json.c src/core/agent/skillmd.c src/core/mcp/mcplib.c src/core/git/wtname.c src/core/git/forgeparse.c src/core/plugin/plugdef.c src/core/plugin/paneldef.c src/core/bot/botfiles.c src/core/bot/memlines.c src/core/agent/modellist.c src/core/agent/modelmeta.c src/core/usage/uparse.c src/core/usage/udb.c src/core/usage/uquery.c src/core/usage/qparse.c src/core/usage/qsign.c src/core/update/manifest.c $<$<NOT:$<BOOL:${WIN32}>>:src/os/autostart_posix.c> src/os/sysfont_lang.c src/ui/editor/docsync.c src/ui/res.c
               src/ui/lang/tr.c src/ui/lang/pack.c src/ui/tray/plugin_menu.c src/ui/look/iconnames_table.c ${YC_MESSAGES} src/ui/kit/tilefx.c src/ui/views/git_tree.c
               ${YC_UNIT_OS}
               src/ui/look/fontface.c src/ui/look/theme.c src/ui/look/themes_builtin.c src/ui/look/stroke.c src/ui/look/icons.c src/ui/look/fileicons.c src/ui/look/brandfill.c src/ui/look/brandicons_table.c
               src/ui/look/filekinds_table.c src/ui/look/look.c src/ui/look/syncolor.c)
if(APPLE)
    if(TARGET rcode_messages)
        add_dependencies(rcode rcode_messages)
        add_dependencies(rcode_unit rcode_messages)
        target_link_libraries(rcode PRIVATE z)
        target_link_libraries(rcode_unit PRIVATE z)
    endif()
    target_sources(rcode_unit PRIVATE src/media/scroll.c src/media/scroll/ScrollMatching.c)
    target_compile_definitions(rcode_unit PRIVATE RCODE_TEST_SCROLL)
endif()
set_target_properties(rcode_unit PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(rcode_unit PRIVATE src third_party/cui/third_party third_party/wuffs)
target_compile_definitions(rcode_unit PRIVATE RCODE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(rcode_unit PRIVATE cui::cui uv_a yyjson rcode_sqlite rcode_zstd rcode_monocypher ghostty_vt)   # ghostty_vt: Wuffs (media/image.c)
if(WIN32)
    target_sources(rcode_unit PRIVATE src/ui/tray/tool_menu.c ${CMAKE_BINARY_DIR}/toolbox_plugin.c)
    target_link_libraries(rcode_unit PRIVATE shell32)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(rcode_unit PRIVATE util)   # forkpty (test_pty)
endif()
if(RCODE_ASAN)
    target_compile_options(rcode_unit PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(rcode_unit PRIVATE -fsanitize=address,undefined)
endif()

option(RCODE_FUZZ "Build the fuzz targets in tests/fuzz (see tools/fuzz.sh)" OFF)
if(RCODE_FUZZ)
    add_subdirectory(tests/fuzz)
endif()

# tools/pixdiff: a screenshot against Winc's reference at three levels (tests/pixel)
add_executable(pixdiff tools/pixdiff.c)
set_target_properties(pixdiff PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(pixdiff PRIVATE third_party/cui/third_party)
if(NOT MSVC)
    target_compile_options(pixdiff PRIVATE -Wno-unused-function)
    target_link_libraries(pixdiff PRIVATE m)
endif()
