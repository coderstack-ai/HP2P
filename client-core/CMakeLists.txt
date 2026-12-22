add_library(client-core STATIC
  client-core-export.cc
  msg.cc
  quic/quic_engine.cc
  wss/wss_client.cc
  udp/udp_client.cc
  mul/mul.cc
  mul/mul_sender.cc
  mul/mul_receiver.cc
  ipv6/ipv6_server.cc)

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
    "${CMAKE_CURRENT_SOURCE_DIR}/udp"
    "${CMAKE_CURRENT_SOURCE_DIR}/mul"
    "${CMAKE_CURRENT_SOURCE_DIR}/ipv6"
    "${CMAKE_CURRENT_SOURCE_DIR}/quic")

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
  target_link_libraries(client-core PRIVATE iphlpapi ws2_32)
endif()

set_target_properties(client-core PROPERTIES
  OUTPUT_NAME client-core)
