add_executable(server-core
  main.cc
  server-core-export.cc
  ws/ws_server.cc
  ws/client_registry.cc
  ws/ws_listener.cc
  ws/ws_session.cc
  udp/udp_server.cc
  tcp/tcp_server.cc)

if(WIN32)
  target_compile_definitions(server-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(server-core
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/ws"
    "${CMAKE_CURRENT_SOURCE_DIR}/udp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tcp")

target_link_libraries(server-core
  PRIVATE
    hybrid_proto
    hybrid_common
    Boost::beast
    Threads::Threads)

if(WIN32)
  target_link_libraries(server-core PRIVATE iphlpapi ws2_32 mswsock)
endif()

set_target_properties(server-core PROPERTIES
  OUTPUT_NAME server-core)

if(MINGW)
  get_filename_component(_hp2p_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
  foreach(_hp2p_runtime libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
    if(EXISTS "${_hp2p_mingw_bin}/${_hp2p_runtime}")
      add_custom_command(TARGET server-core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_hp2p_mingw_bin}/${_hp2p_runtime}"
                "$<TARGET_FILE_DIR:server-core>"
        VERBATIM)
    endif()
  endforeach()
  unset(_hp2p_mingw_bin)
  unset(_hp2p_runtime)
endif()
