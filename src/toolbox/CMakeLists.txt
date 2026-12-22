# 工具箱（src/toolbox）：一个插件的程序，单独打包和更新，不进 RCode.app。版本号写在它的清单里。
set(PACKAGE "${PROJECT_SOURCE_DIR}/packaging/plugins/toolbox")
file(READ "${PACKAGE}/rcode-plugin.json" RCODE_TOOLBOX_MANIFEST)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PACKAGE}/rcode-plugin.json")
string(REGEX MATCH "\"version\": *\"([0-9.]+)\"" RCODE_TOOLBOX_VERSION "${RCODE_TOOLBOX_MANIFEST}")
set(RCODE_TOOLBOX_VERSION "${CMAKE_MATCH_1}")
if(NOT RCODE_TOOLBOX_VERSION)
    message(FATAL_ERROR "工具箱的清单里没有版本号")
endif()

# 同一份程序给 DEV 和正式版用，不带产品的名称和目录：数据目录和名称由启动它的 RCode 给（src/os/tool_host.h）。
set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "RCODE_APP_NAME=\"RCode Toolbox\";RCODE_BUNDLE_ID=\"com.rayelzz.rcode.toolbox\";RCODE_HOME_NAME=\".rcode-toolbox\"")

set(YC_TOOLBOX_OS src/os/tool_host_mac.m src/os/tools_mac.m src/os/tool_selection_mac.m src/os/tool_permissions_mac.m src/os/tool_markup_mac.m
    src/os/tool_freeze_mac.m src/os/tool_ocr_mac.m src/os/tool_whisper_mac.m src/os/tool_documents_mac.m src/os/tool_scroll_mac.m src/os/tool_region_mac.m
    src/os/tool_record_mac.m src/os/tool_player_mac.m src/os/tool_mic_mac.m src/os/tool_socket_mac.m)
set(YC_TOOLBOX_SOURCES ${YC_BASE} src/proto/msg.c src/proto/wire.c ${YC_MEDIA} src/media/scroll.c src/media/scroll/ScrollMatching.c
    src/core/sched.c src/os/env.c src/os/proc.c src/os/proc_posix.c src/os/curl.c src/os/daemon_posix.c src/os/locale_mac.c src/os/memzone.c src/os/memzone_posix.c src/os/trash_mac.m src/os/trash_test.c
    src/os/wake_mac.m src/os/sysfont_mac.c src/os/sysfont_lang.c src/os/filemap_posix.c src/os/shortcut_mac.m
    src/ui/link_socket.c src/ui/lang/tr.c src/ui/lang/pack.c ${YC_MESSAGES}
    src/ui/kit/kit.c src/ui/kit/widgets.c src/ui/kit/controls.c src/ui/kit/press.c src/ui/kit/tile.c src/ui/kit/tilefx.c src/ui/kit/project_glass.c ${PROJECT_BINARY_DIR}/project_glass_data.c
    src/ui/look/theme.c src/ui/look/themes_builtin.c src/ui/look/look.c src/ui/look/motion.c src/ui/look/icons.c src/ui/look/stroke.c src/ui/look/brandfill.c src/ui/look/brandicons_table.c
    src/ui/look/fonts.c src/ui/look/fontface.c src/ui/look/fontlist.c src/ui/look/textfit.c src/ui/look/syncolor.c ${PROJECT_BINARY_DIR}/logo_png.c
    src/toolbox/main.c src/toolbox/host.c src/toolbox/service.c src/toolbox/windows.c src/toolbox/prefs.c src/toolbox/page.c src/toolbox/text.c
    src/toolbox/store.c src/toolbox/archive.c src/toolbox/image.c src/toolbox/stitch.c src/toolbox/voice.c src/toolbox/cloud.c src/toolbox/stream.c src/toolbox/realtime.c src/toolbox/translate.c
    src/toolbox/window.c src/toolbox/win_capture.c src/toolbox/win_library.c src/toolbox/win_movie.c src/toolbox/win_card.c src/toolbox/annotations.c
    ${YC_TOOLBOX_OS})

list(TRANSFORM YC_TOOLBOX_OS PREPEND ${PROJECT_SOURCE_DIR}/)
list(TRANSFORM YC_TOOLBOX_SOURCES PREPEND ${PROJECT_SOURCE_DIR}/ REGEX "^[^/]")
set_source_files_properties(${PROJECT_BINARY_DIR}/project_glass_data.c ${PROJECT_BINARY_DIR}/logo_png.c ${YC_MESSAGES} PROPERTIES GENERATED TRUE)
add_executable(RCodeToolbox ${YC_TOOLBOX_SOURCES})
set_target_properties(RCodeToolbox PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/toolbox/bin")
set_source_files_properties(${YC_TOOLBOX_OS} ${PROJECT_SOURCE_DIR}/src/os/shortcut_mac.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
target_include_directories(RCodeToolbox PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/third_party/wuffs ${PROJECT_SOURCE_DIR}/third_party/cui/third_party)
target_compile_definitions(RCodeToolbox PRIVATE RCODE_TOOLBOX_VERSION="${RCODE_TOOLBOX_VERSION}" RCODE_VERSION_TEXT="${RCODE_TOOLBOX_VERSION}")
target_link_libraries(RCodeToolbox PRIVATE cui::cui uv_a yyjson rcode_sqlite rcode_zstd ghostty_vt curl z
    "-framework Cocoa" "-framework CoreText" "-framework ApplicationServices" "-framework Security" "-framework AVFoundation" "-framework ImageIO" "-framework CoreImage"
    "-framework Vision" "-framework NaturalLanguage" "-framework CoreML" "-framework CoreMedia" "-framework CoreVideo" "-framework ScreenCaptureKit" "-framework Speech" "-framework Carbon")
target_compile_options(RCodeToolbox PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
# 单个可执行文件没有应用包，名称和用途说明放进它自己的 __info_plist 段。
configure_file("${PACKAGE}/Info.plist.in" "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
target_link_options(RCodeToolbox PRIVATE "-Wl,-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_BINARY_DIR}/Info.plist" "-Wl,-dead_strip")
set_property(TARGET RCodeToolbox APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
if(RCODE_ASAN)
    target_compile_options(RCodeToolbox PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(RCodeToolbox PRIVATE -fsanitize=address,undefined)
endif()
if(TARGET rcode_messages)
    add_dependencies(RCodeToolbox rcode_messages)
endif()

# 构建目录里的 toolbox/ 就是完整的插件文件夹：在 设置 > 插件 里从文件夹安装，或由 tools/package-toolbox.sh 打包。
set(FOLDER "${PROJECT_BINARY_DIR}/toolbox")
configure_file("${PACKAGE}/rcode-plugin.json" "${FOLDER}/rcode-plugin.json" COPYONLY)
foreach(text LICENSE NOTICE THIRD-PARTY-LICENSES.txt)
    configure_file("${PROJECT_SOURCE_DIR}/${text}" "${FOLDER}/${text}" COPYONLY)
endforeach()
configure_file("${PROJECT_SOURCE_DIR}/native/macos/LICENSE" "${FOLDER}/RayType-AGPL-3.0.txt" COPYONLY)
# 系统翻译只有 Swift 接口，单独一个小程序。其余部分不链接 Swift 运行库。
add_custom_command(OUTPUT "${FOLDER}/bin/RCodeTranslation"
    COMMAND /bin/bash "${PROJECT_SOURCE_DIR}/tools/build-translation.sh" "${PROJECT_SOURCE_DIR}/src/toolbox/Translation.swift" "${FOLDER}/bin/RCodeTranslation" ${CMAKE_OSX_ARCHITECTURES}
    DEPENDS Translation.swift "${PROJECT_SOURCE_DIR}/tools/build-translation.sh" VERBATIM)
add_custom_target(RCodeTranslation ALL DEPENDS "${FOLDER}/bin/RCodeTranslation")
