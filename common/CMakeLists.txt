add_library(hybrid_common STATIC
  logger.cc
  utils.cc)

target_include_directories(hybrid_common PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(hybrid_common PUBLIC Threads::Threads)
set_target_properties(hybrid_common PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(hybrid_proto STATIC)

file(MAKE_DIRECTORY
  "${CMAKE_CURRENT_BINARY_DIR}/generated"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/ws"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/udp")

protobuf_generate(
  TARGET hybrid_proto
  LANGUAGE cpp
  PROTOS
    "${CMAKE_CURRENT_SOURCE_DIR}/proto/ws/ws.proto"
    "${CMAKE_CURRENT_SOURCE_DIR}/proto/udp/udp.proto"
  IMPORT_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/proto"
  PROTOC_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_include_directories(hybrid_proto SYSTEM PUBLIC
  "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(hybrid_proto PUBLIC protobuf::libprotobuf)
set_target_properties(hybrid_proto PROPERTIES POSITION_INDEPENDENT_CODE ON)