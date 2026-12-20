# The session archive is built before the SDK's final prefix is known. Bind its resource
# location once in the consuming build, including for sessions created inside the archive.
function(_rmlui_visual_agent_location source entry)
  if(TARGET rmlui_visual_agent_location)
    return()
  endif()
  add_library(rmlui_visual_agent_location STATIC EXCLUDE_FROM_ALL "${source}")
  set_target_properties(rmlui_visual_agent_location PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_compile_definitions(rmlui_visual_agent_location PRIVATE "RMLUI_VISUAL_AGENT_ENTRY=\"${entry}\"")
  if(MSVC)
    target_compile_options(rmlui_visual_agent_location PRIVATE /utf-8)
  endif()
endfunction()
