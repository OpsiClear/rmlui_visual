cmake_minimum_required(VERSION 3.22)
# Fails when a core/<target> or modules/<target> file includes something its target may not depend on, or an
# apps/<app> file includes a private header. Usage: cmake -DROOT=<dir holding core/> -P CheckBoundaries.cmake
if(NOT ROOT)
  message(FATAL_ERROR "Pass -DROOT=<directory containing core/>")
endif()

# Allowed dependencies, one "target=dep+dep" entry per target. Later tasks append here.
set(allowed
  "model=model"
  "extensions=model+extensions"
  "workbench=model+extensions+workbench"
  "operators=model+operators"
  "jobs=jobs"
  "web_bridge=model+extensions+operators+jobs+web_bridge"
  "project=model+operators+project"
  "animation=model+operators+animation"
  "scene_model=model+operators+scene_model"
  "inspector_model=model+operators+scene_model+inspector_model"
  "timeline_model=model+operators+scene_model+animation+timeline_model"
  "node_graph_model=model+node_graph_model"
  "session=model+extensions+operators+jobs+project+animation+scene_model+inspector_model+timeline_model+web_bridge+session"
  "gpu_dawn=model+extensions+workbench+gpu_dawn"
  "module=model+extensions+workbench+operators+module"
  "scene=model+extensions+workbench+operators+module+scene_model+scene"
  "inspector=model+extensions+workbench+operators+module+scene+scene_model+inspector_model+inspector"
  "viewport=model+extensions+workbench+operators+module+scene+scene_model+gpu_dawn+viewport"
  "viewport2d=model+extensions+workbench+operators+jobs+module+scene+scene_model+gpu_dawn+viewport2d"
  "timeline=model+extensions+workbench+operators+module+scene+scene_model+animation+timeline_model+canvas+timeline"
  "canvas=model+extensions+workbench+canvas"
  "node_graph=model+extensions+workbench+canvas+node_graph_model+node_graph")
# Targets that must stay free of RmlUi, GLFW and native accessibility toolkits.
set(headless_targets model extensions operators jobs project animation scene_model inspector_model timeline_model node_graph_model session web_bridge)
# The only targets that may include Dawn's webgpu/ and dawn/ headers.
set(gpu_targets gpu_dawn viewport viewport2d)

set(targets "")
foreach(entry IN LISTS allowed)
  string(REGEX REPLACE "=.*" "" name "${entry}")
  string(REGEX REPLACE "^[^=]*=" "" deps "${entry}")
  string(REPLACE "+" ";" deps "${deps}")
  set(allowed_${name} ${deps})
  list(APPEND targets ${name})
endforeach()

# Header name -> owning target. Targets live in core/ and modules/. Apps live in apps/ and may include every
# target's public headers.
set(found_any FALSE)
file(GLOB target_dirs LIST_DIRECTORIES true "${ROOT}/core/*" "${ROOT}/modules/*")
file(GLOB app_dirs LIST_DIRECTORIES true "${ROOT}/apps/*")
set(violations "")
foreach(dir IN LISTS target_dirs)
  if(NOT IS_DIRECTORY "${dir}")
    continue()
  endif()
  cmake_path(GET dir FILENAME owner)
  file(GLOB_RECURSE headers RELATIVE "${dir}/include/rmlui_visual" "${dir}/include/rmlui_visual/*")
  foreach(header IN LISTS headers)
    if(DEFINED owner_of_${header} AND NOT owner_of_${header} STREQUAL owner)
      list(APPEND violations "rmlui_visual/${header} is declared by both ${owner_of_${header}} and ${owner}")
    endif()
    set(owner_of_${header} ${owner})
  endforeach()
endforeach()

# Each unit is "<name>|<directory>|<kind>".
set(units "")
foreach(dir IN LISTS target_dirs)
  if(IS_DIRECTORY "${dir}")
    cmake_path(GET dir FILENAME owner)
    cmake_path(GET dir PARENT_PATH parent)
    cmake_path(GET parent FILENAME group)
    if(NOT owner IN_LIST targets)
      list(APPEND violations "${group}/${owner} has no entry in the allowed-dependency map")
    else()
      list(APPEND units "${owner}|${dir}|target")
    endif()
  endif()
endforeach()
foreach(dir IN LISTS app_dirs)
  if(IS_DIRECTORY "${dir}")
    cmake_path(GET dir FILENAME owner)
    list(APPEND units "${owner}|${dir}|app")
  endif()
endforeach()
foreach(unit IN LISTS units)
  string(REPLACE "|" ";" parts "${unit}")
  list(GET parts 0 target)
  list(GET parts 1 base)
  list(GET parts 2 kind)
  if(kind STREQUAL "target")
    set(found_any TRUE)
  endif()
  file(GLOB_RECURSE files "${base}/include/*" "${base}/src/*")
  foreach(file IN LISTS files)
    file(RELATIVE_PATH shown "${ROOT}" "${file}")
    file(RELATIVE_PATH inside_unit "${base}" "${file}")
    file(STRINGS "${file}" lines)
    set(number 0)
    foreach(line IN LISTS lines)
      math(EXPR number "${number} + 1")
      if(NOT line MATCHES "^[ \t]*#[ \t]*(include|import)[ \t]*([<\"])([^>\"]+)[>\"]")
        continue()
      endif()
      set(open "${CMAKE_MATCH_2}")
      set(what "${CMAKE_MATCH_3}")
      set(bad "")
      if((inside_unit MATCHES "^include/" OR (kind STREQUAL "target" AND target IN_LIST headless_targets)) AND
          (what MATCHES "^(RmlUi|GLFW|AppKit|Cocoa|atk|atspi)/" OR what MATCHES "RmlUi_" OR
           what MATCHES "^(atk-bridge|uiautomation)[.]h$"))
        set(bad "${what}")
      elseif(kind STREQUAL "target" AND NOT target IN_LIST gpu_targets AND what MATCHES "^(dawn|webgpu)/")
        set(bad "${what}")
      elseif(what MATCHES "^rmlui_visual/(.+)$")
        set(header "${CMAKE_MATCH_1}")
        if(inside_unit MATCHES "^include/" AND NOT inside_unit MATCHES "^include/rmlui_visual/detail/" AND
            header MATCHES "^detail/")
          set(bad "${what} (private detail header)")
        elseif(DEFINED owner_of_${header})
          if(kind STREQUAL "target" AND NOT owner_of_${header} IN_LIST allowed_${target})
            set(bad "${what} (${owner_of_${header}})")
          endif()
        else()
          set(bad "${what} (no target owns it)")
        endif()
      elseif(open STREQUAL "\"")
        cmake_path(GET file PARENT_PATH here)
        set(resolved "")
        foreach(candidate "${here}/${what}" "${base}/src/${what}" "${base}/include/${what}")
          if(EXISTS "${candidate}")
            cmake_path(NORMAL_PATH candidate OUTPUT_VARIABLE resolved)
            break()
          endif()
        endforeach()
        if(resolved)
          cmake_path(IS_PREFIX base "${resolved}" NORMALIZE in_target)
          if(NOT in_target)
            set(bad "\"${what}\"")
          else()
            cmake_path(RELATIVE_PATH resolved BASE_DIRECTORY "${base}" OUTPUT_VARIABLE inside)
            if(NOT inside MATCHES "^(src|include)/")
              set(bad "\"${what}\"")
            endif()
          endif()
        elseif(what MATCHES "[.][.]")
          set(bad "\"${what}\"")
        endif()
      endif()
      if(bad)
        list(APPEND violations "${shown}:${number}: ${target} may not include ${bad}")
      endif()
    endforeach()
  endforeach()
endforeach()

if(NOT found_any)
  message(FATAL_ERROR "no targets found under ${ROOT}/core or ${ROOT}/modules")
endif()
if(violations)
  list(JOIN violations "\n" text)
  message(FATAL_ERROR "${text}")
endif()
