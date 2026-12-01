# Fails when an embedded stylesheet holds a literal color, a literal dp length or a .light override, or reads a
# --color-* role token instead of a --vscode-* color.
# Usage: cmake -DROOT=<repo> -P CheckDesignTokens.cmake
if(NOT ROOT)
  message(FATAL_ERROR "Pass -DROOT=<repository root>")
endif()

set(sheets
  core/workbench/src/default_stylesheet.hpp
  core/workbench/src/status_bar_view.hpp
  core/workbench/src/title_bar_stylesheet.hpp
  core/workbench/src/quick_pick_view.cpp
  core/workbench/src/contrast_stylesheet.hpp)
set(hex "[0-9a-fA-F]")
set(patterns
  "#${hex}${hex}${hex}(${hex}(${hex}(${hex}(${hex}(${hex})?)?)?)?)?([^0-9a-zA-Z_-]|$)"
  "rgba?\\("
  "[0-9.]+dp"
  "(^|[\n,{}])[ \t]*\\.light")

foreach(sheet IN LISTS sheets)
  file(READ "${ROOT}/${sheet}" rest)
  set(blocks 0)
  while(1)
    string(FIND "${rest}" "R\"rcss(" start)
    if(start EQUAL -1)
      break()
    endif()
    string(SUBSTRING "${rest}" ${start} -1 rest)
    string(FIND "${rest}" ")rcss\"" end)
    if(end EQUAL -1)
      message(FATAL_ERROR "${sheet}: unterminated R\"rcss( block")
    endif()
    string(SUBSTRING "${rest}" 0 ${end} block)
    math(EXPR after "${end} + 6")
    string(SUBSTRING "${rest}" ${after} -1 rest)
    math(EXPR blocks "${blocks} + 1")
    foreach(pattern IN LISTS patterns)
      string(REGEX MATCH "${pattern}" hit "${block}")
      if(hit)
        string(STRIP "${hit}" hit)
        message(SEND_ERROR "${sheet}: literal in embedded RCSS: ${hit}")
      endif()
    endforeach()
    string(REGEX MATCH "var\\(--color-[0-9a-zA-Z_-]*" hit "${block}")
    if(hit)
      message(SEND_ERROR "${sheet}: role token in embedded RCSS, read a --vscode-* color instead: ${hit}")
    endif()
  endwhile()
  if(blocks EQUAL 0)
    message(SEND_ERROR "${sheet}: no R\"rcss( block found")
  endif()
endforeach()
