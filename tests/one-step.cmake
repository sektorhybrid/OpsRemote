# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos
#
# A change of look is one step (no. 240): what answers to it must be done
# before the windows are painted again, not "a moment later". Fails when a file
# in src/app that answers to looksChanged, appearanceChanged or to an event of a
# new style, font or palette puts work off there (a timer, a queued call),
# within the same function and the next 14 lines, and neither
#   - holds the change until then, or asks it to call (LookChange), nor
#   - is marked "later: <why it may be seen later>", at the end of the line or
#     in the comment line above it. Such a mark needs the user's yes.
# Work put off by a function that is called from there is not found here: the
# test while running finds it (onesteptest.cpp).
#   cmake -DSOURCE=<project folder> -P tests/one-step.cmake

file(GLOB FILES "${SOURCE}/src/app/*.cpp" "${SOURCE}/src/app/nettools/*.cpp")
set(ANSWERS "looksChanged,|appearanceChanged,|QEvent::(Application)?(Style|Font|Palette)Change")
set(PUT_OFF "singleShot\\(|QueuedConnection|processEvents\\(|deleteLater\\(|[a-zA-Z]imer[.>-]+start\\(")
set(PROBLEMS "")
set(LOOKED_AT 0)
foreach(FILE IN LISTS FILES)
    file(RELATIVE_PATH NAME "${SOURCE}" "${FILE}")
    if(NAME MATCHES "test[a-z]*\\.cpp$|layoutcheck\\.cpp$|lookchange\\.cpp$")
        continue() # OpsRemote's own tests, and the change itself
    endif()
    file(READ "${FILE}" TEXT)
    if(NOT TEXT MATCHES "${ANSWERS}")
        continue()
    endif()
    # What means something in a list of CMake.
    string(REPLACE "\\" "/" TEXT "${TEXT}")
    string(REPLACE ";" "," TEXT "${TEXT}")
    string(REPLACE "[" "<" TEXT "${TEXT}")
    string(REPLACE "]" ">" TEXT "${TEXT}")
    string(REPLACE "\n" " ;" TEXT "${TEXT}")
    set(NUMBER 0)
    set(LEFT 0)       # lines still belonging to an answer
    set(HELD FALSE)   # the answer holds the change
    set(MARKED FALSE) # the line above was a mark
    foreach(LINE IN LISTS TEXT)
        math(EXPR NUMBER "${NUMBER} + 1")
        if(LINE MATCHES "${ANSWERS}" AND NOT LINE MATCHES "^ *//")
            math(EXPR LOOKED_AT "${LOOKED_AT} + 1")
            set(LEFT 15)
            set(HELD FALSE)
        elseif(LINE MATCHES "^} ")
            set(LEFT 0)
        endif()
        if(LEFT GREATER 0)
            math(EXPR LEFT "${LEFT} - 1")
            if(LINE MATCHES "LookChange")
                set(HELD TRUE)
            endif()
            if(LINE MATCHES "${PUT_OFF}" AND NOT HELD AND NOT MARKED AND NOT LINE MATCHES "// later: ")
                string(STRIP "${LINE}" LINE)
                string(APPEND PROBLEMS "\n  ${NAME}:${NUMBER}: ${LINE}")
            endif()
        endif()
        if(LINE MATCHES "^ +// .*later: ")
            set(MARKED TRUE)
        else()
            set(MARKED FALSE)
        endif()
    endforeach()
endforeach()
if(PROBLEMS)
    message(FATAL_ERROR "Work put off after a change of look, seen as a second step:${PROBLEMS}\n"
                        "Use LookChange::whenSettled(), or hold a LookChange until it is done "
                        "(src/app/lookchange.h).")
endif()
if(LOOKED_AT LESS 15)
    message(FATAL_ERROR "Only ${LOOKED_AT} answers to a change of look were found: this test no longer reads the sources.")
endif()
message(STATUS "${LOOKED_AT} answers to a change of look, none of them puts work off")
