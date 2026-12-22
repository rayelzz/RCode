# Fuzz targets for the code that parses outside input (CLAUDE.md: JSON-RPC,
# terminal bytes, git output, font files). With a clang that has libFuzzer (Homebrew or
# upstream LLVM) each is a libFuzzer binary; with one that has not (Apple
# clang) each runs the files it is given once (replay.c). tools/fuzz.sh runs them.
include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_FLAGS -fsanitize=fuzzer)
check_c_source_compiles("#include <stddef.h>
#include <stdint.h>
int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n) { (void)d; (void)n; return 0; }" RCODE_HAVE_LIBFUZZER)
unset(CMAKE_REQUIRED_FLAGS)

set(RCODE_FUZZ_SANITIZE -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
if(RCODE_HAVE_LIBFUZZER)
    set(RCODE_FUZZ_COMPILE ${RCODE_FUZZ_SANITIZE} -fsanitize=fuzzer-no-link)
    set(RCODE_FUZZ_LINK -fsanitize=fuzzer,address,undefined)
else()
    set(RCODE_FUZZ_COMPILE ${RCODE_FUZZ_SANITIZE})
    set(RCODE_FUZZ_LINK -fsanitize=address,undefined)
endif()

# the core, with the agent transport replaced (fake_rpc.c) and the large-file
# limits made tiny so short inputs reach every boundary
set(fuzz_core ${RCODE_CORE_SOURCES})
list(REMOVE_ITEM fuzz_core src/core/agent/acp.c)
list(TRANSFORM fuzz_core PREPEND ${PROJECT_SOURCE_DIR}/ REGEX "^[^/]")
set(fuzz_generated ${fuzz_core})   # made while generating, in the root's scope: full paths already, said here again
list(FILTER fuzz_generated INCLUDE REGEX "^${PROJECT_BINARY_DIR}/")
set_source_files_properties(${fuzz_generated} PROPERTIES GENERATED TRUE)
add_library(rcode_fuzz_core STATIC ${fuzz_core} fake_rpc.c)
set_target_properties(rcode_fuzz_core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(rcode_fuzz_core PUBLIC ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/third_party/wuffs ${PROJECT_SOURCE_DIR}/third_party/cui/third_party)
target_compile_options(rcode_fuzz_core PRIVATE ${RCODE_FUZZ_COMPILE})
target_link_libraries(rcode_fuzz_core PUBLIC uv_a yyjson rcode_sqlite rcode_zstd rcode_monocypher ghostty_vt)   # ghostty_vt: Wuffs (media/image.c)
if(UNIX AND NOT APPLE)
    target_link_libraries(rcode_fuzz_core PUBLIC util)
endif()
if(APPLE)
    target_link_libraries(rcode_fuzz_core PUBLIC "-framework Foundation" "-framework Security" "-framework ApplicationServices")   # trash_mac.m; perms_mac.c (the signature, the preflights)
endif()

function(rcode_fuzz name)
    add_executable(${name} ${ARGN})
    if(NOT RCODE_HAVE_LIBFUZZER)
        target_sources(${name} PRIVATE replay.c)
    endif()
    set_target_properties(${name} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
    target_compile_options(${name} PRIVATE ${RCODE_FUZZ_COMPILE})
    target_link_options(${name} PRIVATE ${RCODE_FUZZ_LINK})
    target_link_libraries(${name} PRIVATE rcode_fuzz_core)
endfunction()

rcode_fuzz(fuzz_jsonl fuzz_jsonl.c)
rcode_fuzz(fuzz_wire fuzz_wire.c)
rcode_fuzz(fuzz_git fuzz_git.c)
rcode_fuzz(fuzz_search fuzz_search.c)
rcode_fuzz(fuzz_runconfig fuzz_runconfig.c)
rcode_fuzz(fuzz_rx fuzz_rx.c ${PROJECT_SOURCE_DIR}/src/text/rx.c)
rcode_fuzz(fuzz_definition fuzz_definition.c ${PROJECT_SOURCE_DIR}/src/syntax/definition.c ${PROJECT_SOURCE_DIR}/src/text/rx.c
           ${PROJECT_SOURCE_DIR}/src/syntax/lang_table.c ${PROJECT_SOURCE_DIR}/src/syntax/lang.c ${PROJECT_SOURCE_DIR}/src/syntax/lexer.c)
rcode_fuzz(fuzz_symbols fuzz_symbols.c ${PROJECT_SOURCE_DIR}/src/syntax/symbols.c ${PROJECT_SOURCE_DIR}/src/syntax/scopes.c ${PROJECT_SOURCE_DIR}/src/text/rx.c
           ${PROJECT_SOURCE_DIR}/src/syntax/lang_table.c ${PROJECT_SOURCE_DIR}/src/syntax/lang.c)
rcode_fuzz(fuzz_driver fuzz_driver.c)
rcode_fuzz(fuzz_import fuzz_import.c)
rcode_fuzz(fuzz_usage fuzz_usage.c)
rcode_fuzz(fuzz_quota fuzz_quota.c)
rcode_fuzz(fuzz_forge fuzz_forge.c)
rcode_fuzz(fuzz_plugin fuzz_plugin.c)
rcode_fuzz(fuzz_panel fuzz_panel.c)
rcode_fuzz(fuzz_langpack fuzz_langpack.c ${PROJECT_SOURCE_DIR}/src/ui/lang/pack.c ${PROJECT_SOURCE_DIR}/src/ui/lang/tr.c ${PROJECT_SOURCE_DIR}/src/ui/lang/tr_table.c)
rcode_fuzz(fuzz_tooldetail fuzz_tooldetail.c)
rcode_fuzz(fuzz_models fuzz_models.c)
rcode_fuzz(fuzz_modelmeta fuzz_modelmeta.c)
rcode_fuzz(fuzz_image fuzz_image.c)
rcode_fuzz(fuzz_wtinclude fuzz_wtinclude.c)
rcode_fuzz(fuzz_lint fuzz_lint.c)
rcode_fuzz(fuzz_suggest fuzz_suggest.c)
rcode_fuzz(fuzz_roles fuzz_roles.c)
rcode_fuzz(fuzz_update fuzz_update.c)
rcode_fuzz(fuzz_msgcard fuzz_msgcard.c ${PROJECT_SOURCE_DIR}/src/ui/views/msgcard_data.c)   # J60
rcode_fuzz(fuzz_skillmd fuzz_skillmd.c)
rcode_fuzz(fuzz_textjob fuzz_textjob.c)   # translation.md TR2
rcode_fuzz(fuzz_mcpimport fuzz_mcpimport.c)
rcode_fuzz(fuzz_cmdshim fuzz_cmdshim.c)
rcode_fuzz(fuzz_checkers fuzz_checkers.c)
rcode_fuzz(fuzz_mindmap fuzz_mindmap.c ${PROJECT_SOURCE_DIR}/src/diagram/mindmap.c)
set(fuzz_diagram ${YC_DIAGRAM})
list(TRANSFORM fuzz_diagram PREPEND ${PROJECT_SOURCE_DIR}/)
rcode_fuzz(fuzz_mermaid fuzz_mermaid.c ${fuzz_diagram})
rcode_fuzz(fuzz_http fuzz_http.c)

rcode_fuzz(fuzz_syntax fuzz_syntax.c ${PROJECT_SOURCE_DIR}/src/syntax/lang_table.c ${PROJECT_SOURCE_DIR}/src/syntax/lang.c
           ${PROJECT_SOURCE_DIR}/src/syntax/lexer.c ${PROJECT_SOURCE_DIR}/src/syntax/highlighter.c)

rcode_fuzz(fuzz_synlang fuzz_synlang.c ${PROJECT_SOURCE_DIR}/src/syntax/highlighter.c)   # (the rest of syntax/ is in the core's)

rcode_fuzz(fuzz_text fuzz_text.c ${PROJECT_SOURCE_DIR}/src/text/text.c ${PROJECT_SOURCE_DIR}/src/text/history.c ${PROJECT_SOURCE_DIR}/src/text/indent.c)

rcode_fuzz(fuzz_docsync fuzz_docsync.c ${PROJECT_SOURCE_DIR}/src/ui/editor/docsync.c ${PROJECT_SOURCE_DIR}/src/text/text.c
           ${PROJECT_SOURCE_DIR}/src/text/history.c)
target_link_libraries(fuzz_docsync PRIVATE cui::cui)

rcode_fuzz(fuzz_fontface fuzz_fontface.c ${PROJECT_SOURCE_DIR}/src/ui/look/fontface.c)

rcode_fuzz(fuzz_markdown fuzz_markdown.c)   # the preview's Markdown and HTML (CUI's cui_markdown)
target_link_libraries(fuzz_markdown PRIVATE cui::cui)

rcode_fuzz(fuzz_term fuzz_term.c)
target_include_directories(fuzz_term PRIVATE ${PROJECT_SOURCE_DIR}/third_party/wuffs)
target_link_libraries(fuzz_term PRIVATE ghostty_vt)
rcode_fuzz(fuzz_cron fuzz_cron.c)
rcode_fuzz(fuzz_memlines fuzz_memlines.c)
rcode_fuzz(fuzz_conflict fuzz_conflict.c)
rcode_fuzz(fuzz_csv fuzz_csv.c)
rcode_fuzz(fuzz_gitpath fuzz_gitpath.c)
rcode_fuzz(fuzz_envfile fuzz_envfile.c)
rcode_fuzz(fuzz_theme fuzz_theme.c ${PROJECT_SOURCE_DIR}/src/ui/look/theme.c ${PROJECT_SOURCE_DIR}/src/ui/look/themes_builtin.c)
