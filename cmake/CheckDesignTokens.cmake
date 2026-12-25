# Fails when an embedded stylesheet or a markup source holds a literal color, a literal dp length or a .light
# override, or reads a --color-* role token instead of a --vscode-* color.
# Usage: cmake -DROOT=<repo> -P CheckDesignTokens.cmake
cmake_minimum_required(VERSION 3.22)
if(NOT ROOT)
  message(FATAL_ERROR "Pass -DROOT=<repository root>")
endif()

set(required_rcss
  core/workbench/styles/icon.rcss
  core/workbench/styles/view_header.rcss
  core/workbench/styles/collection.rcss
  core/workbench/styles/activity.rcss
  core/workbench/styles/default.rcss
  core/workbench/styles/title_bar.rcss
  core/workbench/styles/contrast.rcss
  core/workbench/styles/workbench_views.rcss
  modules/inspector/styles/inspector.rcss
  modules/timeline/styles/timeline.rcss)
set(required_sheets
  core/workbench/src/status_bar_view.hpp
  core/workbench/src/quick_pick_view.cpp
  apps/studio/src/studio_stylesheet.hpp)
set(hex "[0-9a-fA-F]")
set(patterns
  "#${hex}${hex}${hex}(${hex}(${hex}(${hex}(${hex}(${hex})?)?)?)?)?([^0-9a-zA-Z_-]|$)"
  "rgba?\\("
  "[0-9]dp([^0-9a-zA-Z_]|$)"
  "(^|[\n,{}])[ \t]*\\.light")

# Views can embed sheets in platform-specific sources and public headers too, or live in standalone .rcss files.
file(GLOB_RECURSE sheets RELATIVE "${ROOT}"
  "${ROOT}/apps/studio/src/*" "${ROOT}/core/workbench/*" "${ROOT}/modules/viewport2d/*")
list(FILTER sheets INCLUDE REGEX "[.](c|cc|cpp|cxx|mm|h|hh|hpp|hxx|inl|ipp|inc)$")
list(APPEND sheets ${required_sheets}
  modules/inspector/include/rmlui_visual/inspector_stylesheet.hpp
  modules/timeline/include/rmlui_visual/timeline_stylesheet.hpp)
list(REMOVE_DUPLICATES sheets)
file(GLOB_RECURSE standalone_rcss RELATIVE "${ROOT}"
  "${ROOT}/core/*.rcss" "${ROOT}/modules/*.rcss" "${ROOT}/apps/studio/*.rcss")
list(APPEND standalone_rcss ${required_rcss})
list(REMOVE_DUPLICATES standalone_rcss)
set(pixel_length [[[0-9]+([.][0-9]+)?px([^0-9A-Za-z_-]|$)]])
foreach(sheet IN LISTS required_rcss)
  if(NOT EXISTS "${ROOT}/${sheet}")
    message(SEND_ERROR "${sheet}: required standalone RCSS file not found")
  endif()
endforeach()
foreach(sheet IN LISTS standalone_rcss)
  if(NOT EXISTS "${ROOT}/${sheet}")
    continue()
  endif()
  file(READ "${ROOT}/${sheet}" block)
  foreach(pattern IN LISTS patterns)
    string(REGEX MATCH "${pattern}" hit "${block}")
    if(hit)
      string(STRIP "${hit}" hit)
      message(SEND_ERROR "${sheet}: literal in RCSS: ${hit}")
    endif()
  endforeach()
  if(sheet MATCHES "^(core/workbench|modules/viewport2d)/" AND block MATCHES "${pixel_length}")
    message(SEND_ERROR "${sheet}: literal pixel length in RCSS: ${CMAKE_MATCH_0}")
  endif()
  string(REGEX MATCH "var\\(--color-[0-9a-zA-Z_-]*" hit "${block}")
  if(hit)
    message(SEND_ERROR "${sheet}: role token in RCSS, read a --vscode-* color instead: ${hit}")
  endif()
endforeach()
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
    if(sheet MATCHES "^(core/workbench|modules/viewport2d)/" AND block MATCHES "${pixel_length}")
      message(SEND_ERROR "${sheet}: literal pixel length in embedded RCSS: ${CMAKE_MATCH_0}")
    endif()
    string(REGEX MATCH "var\\(--color-[0-9a-zA-Z_-]*" hit "${block}")
    if(hit)
      message(SEND_ERROR "${sheet}: role token in embedded RCSS, read a --vscode-* color instead: ${hit}")
    endif()
  endwhile()
  if(blocks EQUAL 0 AND sheet IN_LIST required_sheets)
    message(SEND_ERROR "${sheet}: no R\"rcss( block found")
  endif()
endforeach()

# Sources that build markup with inline styles are scanned whole, so a layout length or a color cannot move from the
# sheets into a style attribute. A swatch's color is host data, formatted at run time, so it is never a literal here.
# Every canvas source and public header is scanned whole too: canvas items name theme color IDs, which the canvas
# reads from the element's --vscode-* variables, so no color value belongs in them. The timeline builds canvas items
# the same way and is scanned whole too.
file(GLOB canvas_sources RELATIVE "${ROOT}" "${ROOT}/core/canvas/src/*" "${ROOT}/core/canvas/include/rmlui_visual/*")
if(NOT canvas_sources)
  message(SEND_ERROR "core/canvas: no sources found")
endif()
file(GLOB timeline_sources RELATIVE "${ROOT}" "${ROOT}/modules/timeline/src/*"
  "${ROOT}/modules/timeline/include/rmlui_visual/*")
if(NOT timeline_sources)
  message(SEND_ERROR "modules/timeline: no sources found")
endif()
file(GLOB inspector_sources RELATIVE "${ROOT}" "${ROOT}/modules/inspector/src/*")
list(FILTER inspector_sources INCLUDE REGEX "[.](c|cc|cpp|cxx|mm|h|hh|hpp|hxx|inl|ipp|inc)$")
set(markup_sources ${canvas_sources} ${timeline_sources} ${inspector_sources}
  core/workbench/src/agent_pane.cpp
  core/workbench/src/collection_view.cpp
  core/workbench/src/context_menu.cpp
  core/workbench/src/dialog_overlay.cpp
  core/workbench/src/jobs_view_pane.cpp
  core/workbench/src/settings_pane.cpp
  core/workbench/src/table_view.cpp
  core/workbench/src/view_elements.hpp
  modules/viewport2d/src/viewport2d_view.cpp)
# A dp unit appended to a computed number is a literal length too.
set(markup_patterns ${patterns} "\"dp[\";]")
foreach(source IN LISTS markup_sources)
  file(READ "${ROOT}/${source}" text)
  if(source MATCHES "^modules/viewport2d/")
    string(REGEX MATCH "${pixel_length}" hit "${text}")
    if(hit)
      message(SEND_ERROR "${source}: literal pixel length in viewport chrome: ${hit}")
    endif()
  endif()
  foreach(pattern IN LISTS markup_patterns)
    string(REGEX MATCH "${pattern}" hit "${text}")
    if(hit)
      string(STRIP "${hit}" hit)
      message(SEND_ERROR "${source}: literal in a scanned source: ${hit}")
    endif()
  endforeach()
  string(REGEX MATCH "var\\(--color-[0-9a-zA-Z_-]*" hit "${text}")
  if(hit)
    message(SEND_ERROR "${source}: role token in a scanned source, read a --vscode-* color instead: ${hit}")
  endif()
endforeach()
