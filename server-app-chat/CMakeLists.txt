add_executable(server-app-chat main.cc)
target_link_libraries(server-app-chat PRIVATE server-core hybrid_common)
set_target_properties(server-app-chat PROPERTIES
  BUILD_RPATH "$ORIGIN"
  INSTALL_RPATH "$ORIGIN")