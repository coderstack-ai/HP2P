add_executable(server-app-chat main.cc)
target_link_libraries(server-app-chat PRIVATE server-core hybrid_common)