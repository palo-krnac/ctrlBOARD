add_executable(ctrleda-cli main.cpp)
target_link_libraries(ctrleda-cli PRIVATE ctrleda::mcp)
ctrleda_utf8_paths(ctrleda-cli)

# The libraries that come with the program sit in a folder beside it.
add_custom_command(TARGET ctrleda-cli POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/libraries $<TARGET_FILE_DIR:ctrleda-cli>/libraries)
