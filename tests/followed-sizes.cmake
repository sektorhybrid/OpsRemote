# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
#
# A size worked out from a font, a style or another part must be worked out
# again when the look changes with the window open. Fails when a file in src/app
# sets a fixed, least or largest size that is not a plain number and is neither
#   - set inside LookChange::follow(…), nor
#   - marked "size: <why it is right after a change>": at the end of the line,
#     in the comment line above it, or in the comment above the whole function.
#   cmake -DSOURCE=<project folder> -P tests/followed-sizes.cmake

file(GLOB FILES "${SOURCE}/src/app/*.cpp" "${SOURCE}/src/app/*.h"
     "${SOURCE}/src/app/nettools/*.cpp" "${SOURCE}/src/app/nettools/*.h")
set(PROBLEMS "")
set(LOOKED_AT 0)
foreach(FILE IN LISTS FILES)
    file(RELATIVE_PATH NAME "${SOURCE}" "${FILE}")
    if(NAME MATCHES "test[a-z]*\\.(cpp|h)$|layoutcheck\\.cpp$")
        continue() # OpsRemote's own tests
    endif()
    file(READ "${FILE}" TEXT)
    if(NOT TEXT MATCHES "set(Fixed|Minimum|Maximum)(Width|Height|Size)\\(")
        continue()
    endif()
    # What means something in a list of CMake.
    string(REPLACE "\\" "/" TEXT "${TEXT}")
    string(REPLACE ";" "," TEXT "${TEXT}")
    string(REPLACE "[" "<" TEXT "${TEXT}")
    string(REPLACE "]" ">" TEXT "${TEXT}")
    string(REPLACE "\n" " ;" TEXT "${TEXT}")
    set(NUMBER 0)
    set(FOLLOWED FALSE)  # inside LookChange::follow(…) of several lines
    set(FUNCTION FALSE)  # inside a function marked as a whole
    set(NEXT FALSE)      # the line above was a mark
    foreach(LINE IN LISTS TEXT)
        math(EXPR NUMBER "${NUMBER} + 1")
        if(LINE MATCHES "^// .*size: ")
            set(FUNCTION TRUE)
        elseif(LINE MATCHES "^} ")
            set(FUNCTION FALSE)
        endif()
        if(LINE MATCHES "LookChange::follow\\(" AND NOT LINE MATCHES "}\\), $")
            set(FOLLOWED TRUE)
        elseif(LINE MATCHES "^ *}\\), $")
            set(FOLLOWED FALSE)
        endif()
        if(LINE MATCHES "set(Fixed|Minimum|Maximum)(Width|Height|Size)\\((.*)$")
            set(VALUE "${CMAKE_MATCH_3}")
            # Numbers, and constants by name (StripWidth, QWIDGETSIZE_MAX).
            if(NOT VALUE MATCHES "^(-?[0-9]+|[A-Z][A-Za-z_]*)(, *(-?[0-9]+|[A-Z][A-Za-z_]*))?\\)")
                math(EXPR LOOKED_AT "${LOOKED_AT} + 1")
                if(NOT FOLLOWED AND NOT FUNCTION AND NOT NEXT AND NOT LINE MATCHES "LookChange::follow\\(|// size: ")
                    string(STRIP "${LINE}" LINE)
                    string(APPEND PROBLEMS "\n  ${NAME}:${NUMBER}: ${LINE}")
                endif()
            endif()
        endif()
        if(LINE MATCHES "^ +// .*size: ")
            set(NEXT TRUE)
        else()
            set(NEXT FALSE)
        endif()
    endforeach()
endforeach()
if(PROBLEMS)
    message(FATAL_ERROR "Sizes that would stay as they were after a change of look:${PROBLEMS}\n"
                        "Override sizeHint(), or set them through LookChange::follow() "
                        "(src/app/lookchange.h).")
endif()
if(LOOKED_AT LESS 20)
    message(FATAL_ERROR "Only ${LOOKED_AT} sizes were found: this test no longer reads the sources.")
endif()
message(STATUS "${LOOKED_AT} worked-out sizes, all of them follow a change of look")
