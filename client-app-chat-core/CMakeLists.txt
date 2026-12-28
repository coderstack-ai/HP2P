enable_language(C)

if(WIN32 OR ANDROID)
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
  target_link_libraries(client-app-chat-core PRIVATE iphlpapi ws2_32 mswsock crypt32 shell32 ole32)
elseif(ANDROID)
  target_link_libraries(client-app-chat-core PRIVATE log m)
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

if(WIN32)
  set(_hp2p_openssl_hints)
  foreach(_hp2p_openssl_prop IMPORTED_LOCATION IMPORTED_LOCATION_RELEASE IMPORTED_IMPLIB IMPORTED_IMPLIB_RELEASE IMPORTED_LOCATION_DEBUG IMPORTED_IMPLIB_DEBUG)
    get_target_property(_hp2p_openssl_lib OpenSSL::Crypto ${_hp2p_openssl_prop})
    if(_hp2p_openssl_lib)
      get_filename_component(_hp2p_openssl_lib_dir "${_hp2p_openssl_lib}" DIRECTORY)
      list(APPEND _hp2p_openssl_hints
        "${_hp2p_openssl_lib_dir}"
        "${_hp2p_openssl_lib_dir}/../bin"
        "${_hp2p_openssl_lib_dir}/../../bin"
        "${_hp2p_openssl_lib_dir}/../../../bin"
        "${_hp2p_openssl_lib_dir}/../../../../bin")
    endif()
  endforeach()
  if(OPENSSL_ROOT_DIR)
    list(APPEND _hp2p_openssl_hints "${OPENSSL_ROOT_DIR}/bin" "${OPENSSL_ROOT_DIR}")
  endif()
  find_file(HP2P_LIBSSL_DLL
    NAMES libssl-4-x64.dll libssl-4.dll libssl-3-x64.dll libssl-3.dll libssl.dll
    PATHS ${_hp2p_openssl_hints}
    NO_DEFAULT_PATH)
  find_file(HP2P_LIBCRYPTO_DLL
    NAMES libcrypto-4-x64.dll libcrypto-4.dll libcrypto-3-x64.dll libcrypto-3.dll libcrypto.dll
    PATHS ${_hp2p_openssl_hints}
    NO_DEFAULT_PATH)
  if(NOT HP2P_LIBSSL_DLL OR NOT HP2P_LIBCRYPTO_DLL)
    message(FATAL_ERROR "未找到 OpenSSL 运行库 DLL")
  endif()
  set(HP2P_LIBSSL_DLL "${HP2P_LIBSSL_DLL}" CACHE FILEPATH "OpenSSL SSL DLL" FORCE)
  set(HP2P_LIBCRYPTO_DLL "${HP2P_LIBCRYPTO_DLL}" CACHE FILEPATH "OpenSSL Crypto DLL" FORCE)
  add_custom_command(TARGET client-app-chat-core POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HP2P_LIBSSL_DLL}" "$<TARGET_FILE_DIR:client-app-chat-core>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${HP2P_LIBCRYPTO_DLL}" "$<TARGET_FILE_DIR:client-app-chat-core>"
    VERBATIM)
  unset(_hp2p_openssl_hints)
  unset(_hp2p_openssl_prop)
  unset(_hp2p_openssl_lib)
  unset(_hp2p_openssl_lib_dir)
endif()
