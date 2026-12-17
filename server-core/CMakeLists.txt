add_library(server-core STATIC
  server-core-export.cc
  src/server.cc
  src/client_registry.cc
  src/ws_listener.cc
  src/ws_session.cc)

if(WIN32)
  target_compile_definitions(server-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(server-core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(server-core
  PRIVATE
    hybrid_proto
    hybrid_common
    Boost::beast
    Threads::Threads)

set_target_properties(server-core PROPERTIES
  OUTPUT_NAME server-core)