cmake_minimum_required(VERSION 3.21)

# Windows 默认使用 Qt 自带的 MinGW。编译器必须在 project() 之前指定。
# 安卓交叉编译会传入 toolchain 文件，这时不能改成主机上的 MinGW。
if(CMAKE_HOST_WIN32 AND NOT CMAKE_CXX_COMPILER AND NOT CMAKE_TOOLCHAIN_FILE)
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

# 可执行文件、动态库和静态库按平台放到各自的安装目录。
# Windows 64 位放到 install-win64，安卓放到 install-android。
# 每个目标再进自己的子目录，例如 install-win64/client-app-chat。
# 多配置生成器默认会再套一层 Release/Debug，这里按配置写死，避免多出这一层。
if(ANDROID)
  set(HYBRID_INSTALL_DIR "${CMAKE_SOURCE_DIR}/install-android")
elseif(WIN32)
  set(HYBRID_INSTALL_DIR "${CMAKE_SOURCE_DIR}/install-win64")
else()
  set(HYBRID_INSTALL_DIR "${CMAKE_SOURCE_DIR}/install")
endif()

function(hybrid_set_target_output target folder)
  if(NOT TARGET "${target}")
    return()
  endif()
  set(_hybrid_out "${HYBRID_INSTALL_DIR}/${folder}")
  set_target_properties("${target}" PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${_hybrid_out}"
    LIBRARY_OUTPUT_DIRECTORY "${_hybrid_out}"
    ARCHIVE_OUTPUT_DIRECTORY "${_hybrid_out}")
  foreach(_hybrid_cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties("${target}" PROPERTIES
      "RUNTIME_OUTPUT_DIRECTORY_${_hybrid_cfg}" "${_hybrid_out}"
      "LIBRARY_OUTPUT_DIRECTORY_${_hybrid_cfg}" "${_hybrid_out}"
      "ARCHIVE_OUTPUT_DIRECTORY_${_hybrid_cfg}" "${_hybrid_out}")
  endforeach()
endfunction()

if(MSVC)
  # /bigobj：Boost.Beast 等重模板翻译单元会超过 COFF 的 65535 节上限（C1128）。
  add_compile_options(/utf-8 /bigobj)
endif()

if(ANDROID)
  if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "当前只准备了 arm64-v8a 的安卓第三方库，收到 ANDROID_ABI=${ANDROID_ABI}")
  endif()
  set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix-android-arm64")
  set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix-android-arm64")
  set(OPENSSL_ROOT_DIR "${CMAKE_SOURCE_DIR}/thirdparty/openssl/prefix-android-arm64"
      CACHE PATH "OpenSSL root" FORCE)
  set(OPENSSL_USE_STATIC_LIBS TRUE)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
elseif(MINGW)
  set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix-mingw")
  set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix-mingw")
  if(NOT OPENSSL_ROOT_DIR)
    set(OPENSSL_ROOT_DIR "${CMAKE_SOURCE_DIR}/thirdparty/openssl/prefix-mingw"
        CACHE PATH "OpenSSL root" FORCE)
  endif()
else()
  set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix")
  set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix")
  if(NOT OPENSSL_ROOT_DIR)
    set(OPENSSL_ROOT_DIR "${CMAKE_SOURCE_DIR}/thirdparty/openssl/prefix"
        CACHE PATH "OpenSSL root" FORCE)
  endif()
endif()
if(NOT EXISTS "${HYBRID_BOOST_PREFIX}")
  message(FATAL_ERROR "未找到 Boost 安装目录: ${HYBRID_BOOST_PREFIX}")
endif()
if(NOT EXISTS "${HYBRID_PROTOBUF_PREFIX}")
  message(FATAL_ERROR "未找到 Protobuf 安装目录: ${HYBRID_PROTOBUF_PREFIX}")
endif()
if(NOT OPENSSL_ROOT_DIR OR NOT EXISTS "${OPENSSL_ROOT_DIR}")
  message(FATAL_ERROR "未找到 OpenSSL 安装目录: ${OPENSSL_ROOT_DIR}")
endif()
if(NOT EXISTS "${OPENSSL_ROOT_DIR}/include/openssl/quic.h")
  message(FATAL_ERROR
    "OpenSSL 缺少 openssl/quic.h，请使用 thirdparty/openssl 编译安装到: ${OPENSSL_ROOT_DIR}")
endif()
# 旧的构建目录可能还缓存着系统 OpenSSL。没有 QUIC 头文件时清掉，重新按 OPENSSL_ROOT_DIR 查找。
if(OPENSSL_INCLUDE_DIR AND NOT EXISTS "${OPENSSL_INCLUDE_DIR}/openssl/quic.h")
  unset(OPENSSL_INCLUDE_DIR CACHE)
  unset(OPENSSL_SSL_LIBRARY CACHE)
  unset(OPENSSL_CRYPTO_LIBRARY CACHE)
endif()
if(UNIX AND NOT ANDROID)
  foreach(_hp2p_ossl_libdir lib lib64)
    if(EXISTS "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
      list(APPEND CMAKE_BUILD_RPATH "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
      list(APPEND CMAKE_INSTALL_RPATH "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
    endif()
  endforeach()
  unset(_hp2p_ossl_libdir)
endif()
message(STATUS "  OpenSSL: ${OPENSSL_ROOT_DIR}")

list(PREPEND CMAKE_PREFIX_PATH "${HYBRID_BOOST_PREFIX}" "${HYBRID_PROTOBUF_PREFIX}")
if(OPENSSL_ROOT_DIR)
  list(PREPEND CMAKE_PREFIX_PATH "${OPENSSL_ROOT_DIR}")
endif()
if(ANDROID)
  # NDK 默认只在 sysroot 里找包，第三方前缀要显式加进查找根目录。
  list(APPEND CMAKE_FIND_ROOT_PATH
    "${HYBRID_BOOST_PREFIX}"
    "${HYBRID_PROTOBUF_PREFIX}"
    "${OPENSSL_ROOT_DIR}")
endif()

find_package(Boost CONFIG REQUIRED COMPONENTS beast)
find_package(protobuf CONFIG REQUIRED)
find_package(Threads REQUIRED)

# 交叉编译安卓时，生成代码必须用主机上的 protoc，不能跑目标机上的编译器。
if(ANDROID)
  set(_hp2p_host_protoc "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix-mingw/bin/protoc.exe")
  if(NOT EXISTS "${_hp2p_host_protoc}")
    message(FATAL_ERROR "未找到主机 protoc: ${_hp2p_host_protoc}")
  endif()
  set(Protobuf_PROTOC_EXECUTABLE "${_hp2p_host_protoc}" CACHE FILEPATH "Host protoc" FORCE)
  if(NOT TARGET protobuf::protoc)
    add_executable(protobuf::protoc IMPORTED GLOBAL)
  endif()
  set_property(TARGET protobuf::protoc PROPERTY IMPORTED_LOCATION "${_hp2p_host_protoc}")
  set_property(TARGET protobuf::protoc PROPERTY IMPORTED_LOCATION_RELEASE "${_hp2p_host_protoc}")
  unset(_hp2p_host_protoc)
endif()

add_subdirectory(common)
if(NOT ANDROID)
  add_subdirectory(server-core)
endif()
add_subdirectory(client-core)
add_subdirectory(client-app-chat-core)
add_subdirectory(client-app-chat)

hybrid_set_target_output(hybrid_common common)
hybrid_set_target_output(hybrid_proto common)
hybrid_set_target_output(server-core server-core)
hybrid_set_target_output(client-core client-core)
hybrid_set_target_output(client-app-chat-core client-app-chat-core)
hybrid_set_target_output(client-app-chat client-app-chat)

# Windows 主机上如果装了 Android Studio，就额外生成安卓工程。
# 安卓必须单独用 NDK 配置，不能和当前的 Windows 编译共用一个构建目录。
if(CMAKE_HOST_WIN32 AND NOT ANDROID)
  set(_hp2p_android_studio "")
  foreach(_hp2p_studio_dir
      "D:/Program Files/Android/Android Studio"
      "C:/Program Files/Android/Android Studio"
      "$ENV{ProgramFiles}/Android/Android Studio"
      "$ENV{LOCALAPPDATA}/Programs/Android Studio")
    if(EXISTS "${_hp2p_studio_dir}/bin/studio64.exe")
      set(_hp2p_android_studio "${_hp2p_studio_dir}")
      break()
    endif()
  endforeach()

  if(_hp2p_android_studio STREQUAL "")
    message(STATUS "未检测到 Android Studio，跳过安卓生成")
  else()
    set(_hp2p_android_sdk "")
    foreach(_hp2p_sdk_dir
        "$ENV{ANDROID_SDK_ROOT}"
        "$ENV{ANDROID_HOME}"
        "$ENV{LOCALAPPDATA}/Android/Sdk"
        "C:/Users/Administrator/AppData/Local/Android/Sdk")
      if(NOT _hp2p_sdk_dir STREQUAL "" AND EXISTS "${_hp2p_sdk_dir}/platform-tools")
        set(_hp2p_android_sdk "${_hp2p_sdk_dir}")
        break()
      endif()
    endforeach()

    set(_hp2p_android_ndk "")
    if(NOT _hp2p_android_sdk STREQUAL "" AND EXISTS "${_hp2p_android_sdk}/ndk/30.0.16248370")
      set(_hp2p_android_ndk "${_hp2p_android_sdk}/ndk/30.0.16248370")
    elseif(NOT _hp2p_android_sdk STREQUAL "" AND EXISTS "${_hp2p_android_sdk}/ndk")
      file(GLOB _hp2p_ndk_dirs LIST_DIRECTORIES true "${_hp2p_android_sdk}/ndk/*")
      list(SORT _hp2p_ndk_dirs)
      list(REVERSE _hp2p_ndk_dirs)
      foreach(_hp2p_ndk_dir ${_hp2p_ndk_dirs})
        if(EXISTS "${_hp2p_ndk_dir}/build/cmake/android.toolchain.cmake")
          set(_hp2p_android_ndk "${_hp2p_ndk_dir}")
          break()
        endif()
      endforeach()
      unset(_hp2p_ndk_dirs)
      unset(_hp2p_ndk_dir)
    endif()

    set(_hp2p_android_qt "D:/ProgramData/Qt/6.12.1/android_arm64_v8a")
    set(_hp2p_android_ready TRUE)
    if(NOT EXISTS "${_hp2p_android_studio}/jbr/bin/java.exe")
      message(STATUS "已检测到 Android Studio，但未找到自带 JDK，跳过安卓生成")
      set(_hp2p_android_ready FALSE)
    endif()
    if(_hp2p_android_sdk STREQUAL "" OR _hp2p_android_ndk STREQUAL "" OR NOT EXISTS "${_hp2p_android_ndk}")
      message(STATUS "已检测到 Android Studio，但未找到 Android SDK/NDK，跳过安卓生成")
      set(_hp2p_android_ready FALSE)
    endif()
    if(NOT EXISTS "${_hp2p_android_qt}/lib/cmake/Qt6/qt.toolchain.cmake")
      message(STATUS "已检测到 Android Studio，但未找到 Qt 安卓套件，跳过安卓生成")
      set(_hp2p_android_ready FALSE)
    endif()
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/thirdparty/boost/prefix-android-arm64"
       OR NOT EXISTS "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/prefix-android-arm64"
       OR NOT EXISTS "${CMAKE_SOURCE_DIR}/thirdparty/openssl/prefix-android-arm64")
      message(STATUS "已检测到 Android Studio，但未找到安卓第三方库，跳过安卓生成")
      set(_hp2p_android_ready FALSE)
    endif()

    if(_hp2p_android_ready)
      message(STATUS "已检测到 Android Studio: ${_hp2p_android_studio}")
      message(STATUS "  安卓编译目录: ${CMAKE_SOURCE_DIR}/build-android")
      message(STATUS "  安卓安装目录: ${CMAKE_SOURCE_DIR}/install-android")
      add_custom_target(android-arm64 ALL
        COMMAND "${CMAKE_COMMAND}" --preset android-arm64
        COMMAND "${CMAKE_COMMAND}" --build --preset android-arm64 --parallel 16
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Generate Android in build-android and install-android"
        VERBATIM
        USES_TERMINAL)
    endif()
  endif()

  unset(_hp2p_android_studio)
  unset(_hp2p_studio_dir)
  unset(_hp2p_android_sdk)
  unset(_hp2p_sdk_dir)
  unset(_hp2p_android_ndk)
  unset(_hp2p_android_qt)
  unset(_hp2p_android_ready)
endif()
