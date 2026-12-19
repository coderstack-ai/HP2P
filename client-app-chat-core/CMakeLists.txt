enable_language(C)

if(WIN32)
  add_library(client-app-chat-core SHARED
    client-app-chat-core-export.cc
    src/chat_core.cc
    db/base.cc
    db/account.cc
    sqlite/sqlite3.c)
else()
  add_library(client-app-chat-core STATIC
    client-app-chat-core-export.cc
    src/chat_core.cc
    db/base.cc
    db/account.cc
    sqlite/sqlite3.c)
endif()

target_compile_definitions(client-app-chat-core PRIVATE CHAT_CORE_BUILD)
if(WIN32)
  target_compile_definitions(client-app-chat-core PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN)
endif()

target_include_directories(client-app-chat-core
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sqlite")

find_package(OpenSSL REQUIRED)

target_link_libraries(client-app-chat-core
  PRIVATE
    client-core
    hybrid_common
    hybrid_proto
    Boost::beast
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads)

if(WIN32)
  target_link_libraries(client-app-chat-core PRIVATE iphlpapi ws2_32 crypt32 shell32 ole32)
else()
  target_link_libraries(client-app-chat-core PRIVATE ${CMAKE_DL_LIBS} m)
endif()

if(MSVC)
  set_source_files_properties(sqlite/sqlite3.c PROPERTIES COMPILE_OPTIONS "/w")
else()
  set_source_files_properties(sqlite/sqlite3.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

set_target_properties(client-app-chat-core PROPERTIES
  OUTPUT_NAME client-app-chat-core)
