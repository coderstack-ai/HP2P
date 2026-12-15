add_library(hybrid_proto STATIC)

protobuf_generate(
  TARGET hybrid_proto
  LANGUAGE cpp
  PROTOS "${CMAKE_CURRENT_SOURCE_DIR}/proto/session.proto"
  IMPORT_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/proto"
  PROTOC_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_include_directories(hybrid_proto SYSTEM PUBLIC
  "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(hybrid_proto PUBLIC protobuf::libprotobuf)
set_target_properties(hybrid_proto PROPERTIES POSITION_INDEPENDENT_CODE ON)