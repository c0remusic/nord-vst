# Writes OUT, the header the settings page's ABOUT reads (nord-plugin ticket 25): the plugin's VERSION
# and the commit SRC is built from, "+" after it when tracked files differ from it. Run at every build
# (CMakeLists.txt, nordvst_build_info), the file rewritten only when its text changes, so that a
# build at the same commit recompiles nothing.
execute_process(COMMAND git rev-parse --short=8 HEAD WORKING_DIRECTORY "${SRC}"
                OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY "${SRC}"
                OUTPUT_VARIABLE changes OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT commit)
    set(commit "unknown")
elseif(changes)
    string(APPEND commit "+")
endif()
set(text "#pragma once\n#define NORDVST_VERSION \"${VERSION}\"\n#define NORDVST_COMMIT \"${commit}\"\n")
set(old "")
if(EXISTS "${OUT}")
    file(READ "${OUT}" old)
endif()
if(NOT old STREQUAL text)
    file(WRITE "${OUT}" "${text}")
endif()
