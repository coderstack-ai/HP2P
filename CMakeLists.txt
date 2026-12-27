cmake_minimum_required(VERSION 3.21)

# Windows 默认使用 Qt 自带的 MinGW。编译器必须在 project() 之前指定。
if(CMAKE_HOST_WIN32 AND NOT CMAKE_CXX_COMPILER)
  set(_hybrid_mingw_bin "D:/ProgramData/Qt/Tools/mingw1510_64/bin")
  if(EXISTS "${_hybrid_mingw_bin}/gcc.exe" AND EXISTS "${_hybrid_mingw_bin}/g++.exe")
    set(CMAKE_C_COMPILER "${_hybrid_mingw_bin}/gcc.exe" CACHE FILEPATH "C compiler")
    set(CMAKE_CXX_COMPILER "${_hybrid_mingw_bin}/g++.exe" CACHE FILEPATH "CXX compiler")
  endif()
  unset(_hybrid_mingw_bin)
endif()

project(HybridP2P LANGUAGES CXX)

# 预编译的 protobuf、abseil、Boost 只有 Release（/MD）。
# 单配置生成器停在 Debug 时会用 /MDd 去链接，触发 LNK2038。
if(NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 系统：看 CMake 选定的目标系统，而不是用主机名字猜。
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set(HYBRID_OS "windows")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(HYBRID_OS "linux")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Android")
  set(HYBRID_OS "android")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  set(HYBRID_OS "macos")
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  set(HYBRID_OS "ios")
else()
  message(FATAL_ERROR "Hybrid-P2P 只支持 Windows、Linux、Android、macOS 和 iOS，当前系统是 ${CMAKE_SYSTEM_NAME}")
endif()

# 位数：以编译器实际指针宽度为准。ARM 和 x86 都可能是 32 位或 64 位。
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(HYBRID_BITS 64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(HYBRID_BITS 32)
else()
  message(FATAL_ERROR "无法识别位数，CMAKE_SIZEOF_VOID_P=${CMAKE_SIZEOF_VOID_P}")
endif()

# 架构族：优先用编译器 ABI。Visual Studio 的 CMAKE_SYSTEM_PROCESSOR 有时仍是主机 CPU。
if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID)
  set(_hybrid_arch_raw "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
elseif(CMAKE_C_COMPILER_ARCHITECTURE_ID)
  set(_hybrid_arch_raw "${CMAKE_C_COMPILER_ARCHITECTURE_ID}")
elseif(CMAKE_VS_PLATFORM_NAME)
  set(_hybrid_arch_raw "${CMAKE_VS_PLATFORM_NAME}")
else()
  set(_hybrid_arch_raw "${CMAKE_SYSTEM_PROCESSOR}")
endif()
string(TOLOWER "${_hybrid_arch_raw}" _hybrid_arch_raw)

if(_hybrid_arch_raw MATCHES "aarch64|arm64|arm")
  set(HYBRID_ARCH "arm")
elseif(_hybrid_arch_raw MATCHES "x86_64|amd64|x64|x86|win32|i686|i386")
  set(HYBRID_ARCH "x86")
else()
  message(FATAL_ERROR
    "无法识别架构: ${_hybrid_arch_raw} (CMAKE_SYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR})")
endif()
unset(_hybrid_arch_raw)

set(HYBRID_PLATFORM "${HYBRID_OS}-${HYBRID_ARCH}-${HYBRID_BITS}")

message(STATUS "Hybrid-P2P 平台: ${HYBRID_PLATFORM}")
message(STATUS "  系统: ${HYBRID_OS}")
message(STATUS "  架构: ${HYBRID_ARCH}")
message(STATUS "  位数: ${HYBRID_BITS}")

# 可执行文件、动态库和静态库都生成到源码树的 install 目录。
# 多配置生成器默认会再套一层 Release/Debug，这里按配置写死，避免多出这一层。
set(HYBRID_INSTALL_DIR "${CMAKE_SOURCE_DIR}/install")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${HYBRID_INSTALL_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${HYBRID_INSTALL_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${HYBRID_INSTALL_DIR}")
foreach(_hybrid_cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_hybrid_cfg} "${HYBRID_INSTALL_DIR}")
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${_hybrid_cfg} "${HYBRID_INSTALL_DIR}")
  set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${_hybrid_cfg} "${HYBRID_INSTALL_DIR}")
endforeach()
unset(_hybrid_cfg)

if(MSVC)
  # /bigobj：Boost.Beast 等重模板翻译单元会超过 COFF 的 65535 节上限（C1128）。
  add_compile_options(/utf-8 /bigobj)
endif()

if(MINGW)
  set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix-mingw")
  set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix-mingw")
  if(NOT OPENSSL_ROOT_DIR)
    set(OPENSSL_ROOT_DIR "${CMAKE_SOURCE_DIR}/thirdparty/openssl/prefix-mingw"
        CACHE PATH "OpenSSL root" FORCE)
  endif()
else()
  set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix")
  set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix")
endif()
if(NOT EXISTS "${HYBRID_BOOST_PREFIX}")
  message(FATAL_ERROR "未找到 Boost 安装目录: ${HYBRID_BOOST_PREFIX}")
endif()
if(NOT EXISTS "${HYBRID_PROTOBUF_PREFIX}")
  message(FATAL_ERROR "未找到 Protobuf 安装目录: ${HYBRID_PROTOBUF_PREFIX}")
endif()
if(MINGW AND NOT EXISTS "${OPENSSL_ROOT_DIR}")
  message(FATAL_ERROR "未找到 OpenSSL 安装目录: ${OPENSSL_ROOT_DIR}")
endif()

list(PREPEND CMAKE_PREFIX_PATH "${HYBRID_BOOST_PREFIX}" "${HYBRID_PROTOBUF_PREFIX}")
if(OPENSSL_ROOT_DIR)
  list(PREPEND CMAKE_PREFIX_PATH "${OPENSSL_ROOT_DIR}")
endif()

find_package(Boost CONFIG REQUIRED COMPONENTS beast)
find_package(protobuf CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_subdirectory(common)
if(NOT ANDROID)
  add_subdirectory(server-core)
endif()
add_subdirectory(client-core)
add_subdirectory(client-app-chat-core)
add_subdirectory(client-app-chat)
