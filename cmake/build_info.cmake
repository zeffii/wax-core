# Writes build_info.h (the build's date and the commit it was built from) on every build, touching the file only when the
# text changes, so an unchanged build does not recompile anything. Run by the wax_build_info target: cmake -DSOURCE=.. -DOUT=.. -P
string(TIMESTAMP WAX_BUILD_DATE "%Y-%m-%d")
set(WAX_BUILD_HASH "nogit")
find_package(Git QUIET)
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD WORKING_DIRECTORY "${SOURCE}"
                  OUTPUT_VARIABLE hash OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE failed ERROR_QUIET)
  if(NOT failed AND hash)
    set(WAX_BUILD_HASH "${hash}")
    execute_process(COMMAND "${GIT_EXECUTABLE}" diff --quiet HEAD WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE dirty ERROR_QUIET)
    if(dirty)
      set(WAX_BUILD_HASH "${WAX_BUILD_HASH}+")   # built with changes that are not committed
    endif()
  endif()
endif()
set(text "#pragma once\n// Written by cmake/build_info.cmake on every build.\n#define WAX_BUILD_DATE \"${WAX_BUILD_DATE}\"\n#define WAX_BUILD_HASH \"${WAX_BUILD_HASH}\"\n")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT old STREQUAL text)
  file(WRITE "${OUT}" "${text}")
endif()
