add_executable(client-app-chat main.cc)
target_link_libraries(client-app-chat PRIVATE client-core hybrid_common)
set_target_properties(client-app-chat PROPERTIES
  BUILD_RPATH "$ORIGIN"
  INSTALL_RPATH "$ORIGIN")
