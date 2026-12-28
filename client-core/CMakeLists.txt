add_library(client-core STATIC
  client-core-export.cc
  user/msg.cc
  user/quic/quic.cc
  server/wss_client.cc
  server/udp_client.cc
  server/tcp_client.cc
  user/udp/udp_server.cc
  mul/mul.cc
  mul/mul_sender.cc
  mul/mul_receiver.cc)

if(WIN32)
  target_compile_definitions(client-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(client-core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/server"
    "${CMAKE_CURRENT_SOURCE_DIR}/user"
    "${CMAKE_CURRENT_SOURCE_DIR}/user/udp"
    "${CMAKE_CURRENT_SOURCE_DIR}/user/quic"
    "${CMAKE_CURRENT_SOURCE_DIR}/mul")

find_package(OpenSSL REQUIRED)

target_link_libraries(client-core
  PRIVATE
    hybrid_proto
    hybrid_common
    Boost::beast
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads)

if(WIN32)
  target_link_libraries(client-core PRIVATE iphlpapi ws2_32 mswsock crypt32)
endif()

set_target_properties(client-core PROPERTIES
  OUTPUT_NAME client-core
  POSITION_INDEPENDENT_CODE ON)
