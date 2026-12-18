add_library(client-core STATIC
  client-core-export.cc
  wss/WSSClient.cc
  udp/UDPClient.cc)

if(WIN32)
  target_compile_definitions(client-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(client-core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/wss"
    "${CMAKE_CURRENT_SOURCE_DIR}/udp")

find_package(OpenSSL REQUIRED)

target_link_libraries(client-core
  PRIVATE
    hybrid_proto
    hybrid_common
    Boost::beast
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads)

set_target_properties(client-core PROPERTIES
  OUTPUT_NAME client-core)
