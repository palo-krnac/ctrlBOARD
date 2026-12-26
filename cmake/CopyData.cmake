# Copies the libraries or the examples beside the program, and takes away there what is no longer among them:
#   cmake -DFROM=libraries -DTO=<folder> -P cmake/CopyData.cmake
# Left out is what only serves their repositories: the scripts that make them, lists and git's own files.
cmake_minimum_required(VERSION 3.21)
file(REAL_PATH "${FROM}" from)
file(REAL_PATH "${TO}" to)
file(GLOB_RECURSE wanted RELATIVE "${from}" "${from}/*")
list(FILTER wanted EXCLUDE REGEX "(^|/)(\\.git|\\.github|tools|__pycache__)(/|$)|(^|/)(index|packs)\\.json$|(^|/)\\.gitignore$")
file(GLOB_RECURSE present RELATIVE "${to}" "${to}/*")
foreach(file IN LISTS present)
  if(NOT file IN_LIST wanted)
    file(REMOVE "${to}/${file}")
  endif()
endforeach()
foreach(file IN LISTS wanted)
  get_filename_component(folder "${to}/${file}" DIRECTORY)
  file(COPY "${from}/${file}" DESTINATION "${folder}")
endforeach()
