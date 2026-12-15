add_executable(ctrlboard-cli main.cpp)
target_link_libraries(ctrlboard-cli PRIVATE ctrlboard::mcp)
ctrlboard_utf8_paths(ctrlboard-cli)

# The libraries that come with the program sit in a folder beside it.
add_custom_command(TARGET ctrlboard-cli POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/libraries $<TARGET_FILE_DIR:ctrlboard-cli>/libraries)
