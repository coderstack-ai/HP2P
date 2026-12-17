add_library(client-core SHARED
  client-core-export.cc
  src/client.cc)

target_compile_definitions(client-core PRIVATE CLIENT_CORE_BUILD)
if(WIN32)
  target_compile_definitions(client-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(client-core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_link_libraries(client-core
  PRIVATE
    hybrid_proto
    hybrid_common
    Boost::beast
    Threads::Threads)

set_target_properties(client-core PROPERTIES
  OUTPUT_NAME client-core
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
  WINDOWS_EXPORT_ALL_SYMBOLS OFF)

if(HYBRID_OS STREQUAL "windows")
  message(STATUS "client-core 输出: DLL")
else()
  message(STATUS "client-core 输出: SO")
endif()
