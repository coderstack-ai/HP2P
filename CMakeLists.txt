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

# 编译产物留在 build 目录。执行 cmake --install 时再安装到前缀目录。
# 每个目标进自己的子目录，例如 install/client-app-chat。
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX "${CMAKE_BINARY_DIR}/install" CACHE PATH "Install prefix" FORCE)
endif()

function(hybrid_install_target target folder)
  if(NOT TARGET "${target}")
    return()
  endif()
  install(TARGETS "${target}"
    RUNTIME DESTINATION "${folder}"
    LIBRARY DESTINATION "${folder}"
    ARCHIVE DESTINATION "${folder}"
    BUNDLE DESTINATION "${folder}")
endfunction()

if(MSVC)
  # /bigobj：Boost.Beast 等重模板翻译单元会超过 COFF 的 65535 节上限（C1128）。
  add_compile_options(/utf-8 /bigobj)
endif()

# 第三方库按 thirdparty/README.md 安装到各平台的 build-*/install。
if(HYBRID_OS STREQUAL "windows" AND HYBRID_ARCH STREQUAL "x86" AND HYBRID_BITS EQUAL 64)
  set(HYBRID_TP_BUILD "build-x86-win64")
elseif(HYBRID_OS STREQUAL "android" AND HYBRID_ARCH STREQUAL "arm" AND HYBRID_BITS EQUAL 64)
  set(HYBRID_TP_BUILD "build-arm64-android")
elseif(HYBRID_OS STREQUAL "linux" AND HYBRID_ARCH STREQUAL "x86" AND HYBRID_BITS EQUAL 64)
  set(HYBRID_TP_BUILD "build-x86-linux64")
elseif(HYBRID_OS STREQUAL "macos" AND HYBRID_ARCH STREQUAL "arm" AND HYBRID_BITS EQUAL 64)
  set(HYBRID_TP_BUILD "build-arm64-mac")
elseif(HYBRID_OS STREQUAL "ios" AND HYBRID_ARCH STREQUAL "arm" AND HYBRID_BITS EQUAL 64)
  set(HYBRID_TP_BUILD "build-arm64-iphone")
else()
  message(FATAL_ERROR
    "未准备该平台的第三方库: ${HYBRID_PLATFORM}。请按 thirdparty/README.md 编译对应的 build-* 目录。")
endif()

set(HYBRID_BOOST_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/boost/${HYBRID_TP_BUILD}/install")
set(HYBRID_PROTOBUF_PREFIX "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/${HYBRID_TP_BUILD}/install")
set(OPENSSL_ROOT_DIR "${CMAKE_SOURCE_DIR}/thirdparty/openssl/${HYBRID_TP_BUILD}/install"
    CACHE PATH "OpenSSL root" FORCE)
if(ANDROID OR IOS)
  set(OPENSSL_USE_STATIC_LIBS TRUE)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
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
# FindOpenSSL 还会缓存 LIB_EAY / SSL_EAY。旧的 prefix-mingw 路径必须一起清掉。
set(_hp2p_openssl_stale FALSE)
file(TO_CMAKE_PATH "${OPENSSL_ROOT_DIR}" _hp2p_openssl_root)
foreach(_hp2p_ossl_var
    OPENSSL_INCLUDE_DIR
    OPENSSL_CRYPTO_LIBRARY
    OPENSSL_SSL_LIBRARY
    LIB_EAY
    SSL_EAY
    LIB_EAY_DEBUG
    LIB_EAY_RELEASE
    SSL_EAY_DEBUG
    SSL_EAY_RELEASE)
  if(${_hp2p_ossl_var})
    file(TO_CMAKE_PATH "${${_hp2p_ossl_var}}" _hp2p_ossl_cached)
    if(NOT _hp2p_ossl_cached MATCHES "^${_hp2p_openssl_root}" OR
       NOT EXISTS "${${_hp2p_ossl_var}}")
      set(_hp2p_openssl_stale TRUE)
    endif()
  endif()
endforeach()
if(_hp2p_openssl_stale)
  foreach(_hp2p_ossl_var
      OPENSSL_INCLUDE_DIR
      OPENSSL_CRYPTO_LIBRARY
      OPENSSL_SSL_LIBRARY
      LIB_EAY
      SSL_EAY
      LIB_EAY_DEBUG
      LIB_EAY_RELEASE
      SSL_EAY_DEBUG
      SSL_EAY_RELEASE)
    unset(${_hp2p_ossl_var} CACHE)
  endforeach()
endif()
unset(_hp2p_openssl_stale)
unset(_hp2p_openssl_root)
unset(_hp2p_ossl_var)
unset(_hp2p_ossl_cached)
if(UNIX AND NOT ANDROID)
  foreach(_hp2p_ossl_libdir lib lib64)
    if(EXISTS "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
      list(APPEND CMAKE_BUILD_RPATH "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
      list(APPEND CMAKE_INSTALL_RPATH "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
    endif()
  endforeach()
  unset(_hp2p_ossl_libdir)
endif()
message(STATUS "  Boost: ${HYBRID_BOOST_PREFIX}")
message(STATUS "  Protobuf: ${HYBRID_PROTOBUF_PREFIX}")
message(STATUS "  OpenSSL: ${OPENSSL_ROOT_DIR}")

list(PREPEND CMAKE_PREFIX_PATH "${HYBRID_BOOST_PREFIX}" "${HYBRID_PROTOBUF_PREFIX}")
if(OPENSSL_ROOT_DIR)
  list(PREPEND CMAKE_PREFIX_PATH "${OPENSSL_ROOT_DIR}")
endif()
if(NOT Qt6_DIR)
  if(ANDROID AND EXISTS "$ENV{HOME}/Qt/6.12.1/android_arm64_v8a/lib/cmake/Qt6/Qt6Config.cmake")
    list(PREPEND CMAKE_PREFIX_PATH "$ENV{HOME}/Qt/6.12.1/android_arm64_v8a")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
         EXISTS "$ENV{HOME}/Qt/6.12.1/gcc_64/lib/cmake/Qt6/Qt6Config.cmake")
    list(PREPEND CMAKE_PREFIX_PATH "$ENV{HOME}/Qt/6.12.1/gcc_64")
  endif()
endif()
if(Boost_DIR)
  file(TO_CMAKE_PATH "${Boost_DIR}" _hp2p_boost_dir)
  file(TO_CMAKE_PATH "${HYBRID_BOOST_PREFIX}" _hp2p_boost_root)
  if(NOT _hp2p_boost_dir MATCHES "^${_hp2p_boost_root}")
    unset(Boost_DIR CACHE)
  endif()
  unset(_hp2p_boost_dir)
  unset(_hp2p_boost_root)
endif()
if(protobuf_DIR)
  file(TO_CMAKE_PATH "${protobuf_DIR}" _hp2p_protobuf_dir)
  file(TO_CMAKE_PATH "${HYBRID_PROTOBUF_PREFIX}" _hp2p_protobuf_root)
  if(NOT _hp2p_protobuf_dir MATCHES "^${_hp2p_protobuf_root}")
    unset(protobuf_DIR CACHE)
  endif()
  unset(_hp2p_protobuf_dir)
  unset(_hp2p_protobuf_root)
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
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

# 交叉编译时，生成代码必须用主机上的 protoc，不能跑目标机上的编译器。
if(ANDROID OR IOS)
  if(CMAKE_HOST_WIN32)
    set(_hp2p_host_protoc "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/build-x86-win64/install/bin/protoc.exe")
  elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(_hp2p_host_protoc "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/build-x86-linux64/install/bin/protoc")
  elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(_hp2p_host_protoc "${CMAKE_SOURCE_DIR}/thirdparty/protobuf/build-arm64-mac/install/bin/protoc")
  else()
    message(FATAL_ERROR "未准备该主机的 protoc: ${CMAKE_HOST_SYSTEM_NAME}")
  endif()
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

hybrid_install_target(hybrid_common common)
hybrid_install_target(hybrid_proto common)
hybrid_install_target(server-core server-core)
hybrid_install_target(client-core client-core)
hybrid_install_target(client-app-chat-core client-app-chat-core)
hybrid_install_target(client-app-chat client-app-chat)

if(WIN32)
  if(HP2P_LIBSSL_DLL AND HP2P_LIBCRYPTO_DLL)
    install(FILES "${HP2P_LIBSSL_DLL}" "${HP2P_LIBCRYPTO_DLL}"
      DESTINATION client-app-chat)
    install(FILES "${HP2P_LIBSSL_DLL}" "${HP2P_LIBCRYPTO_DLL}"
      DESTINATION client-app-chat-core)
  endif()
  if(TARGET client-app-chat-core)
    install(TARGETS client-app-chat-core
      RUNTIME DESTINATION client-app-chat
      LIBRARY DESTINATION client-app-chat
      ARCHIVE DESTINATION client-app-chat)
  endif()
  if(TARGET client-app-chat)
    if(NOT HP2P_WINDEPLOYQT)
      message(FATAL_ERROR "未找到 windeployqt")
    endif()
    if(NOT HP2P_ISCC)
      find_program(HP2P_ISCC ISCC
        HINTS "D:/Program Files/Inno Setup 7"
        NO_DEFAULT_PATH)
    endif()
    if(NOT HP2P_ISCC)
      message(FATAL_ERROR "未找到 Inno Setup 7: D:/Program Files/Inno Setup 7/ISCC.exe")
    endif()
    get_filename_component(_hp2p_qt_bin "${HP2P_WINDEPLOYQT}" DIRECTORY)
    find_program(HP2P_QTPATHS qtpaths HINTS "${_hp2p_qt_bin}" NO_DEFAULT_PATH)
    if(NOT HP2P_QTPATHS)
      message(FATAL_ERROR "未找到 qtpaths: ${_hp2p_qt_bin}")
    endif()
    # 子目录的 install 脚本先执行，HP2PChat.exe 由本文件稍后装入。
    # 因此在全部目标装完后，再部署 Qt 动态库，并用该目录生成 win64 安装包。
    install(CODE "
      set(_hp2p_deploy_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/client-app-chat\")
      set(_hp2p_deploy_exe \"\${_hp2p_deploy_dir}/HP2PChat.exe\")
      set(_hp2p_setup_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\")
      if(NOT EXISTS \"\${_hp2p_deploy_exe}\")
        message(FATAL_ERROR \"未找到已安装的 HP2PChat.exe: \${_hp2p_deploy_exe}\")
      endif()
      message(STATUS \"Deploying Qt runtime to \${_hp2p_deploy_dir}\")
      execute_process(
        COMMAND \"${HP2P_WINDEPLOYQT}\"
                --qtpaths \"${HP2P_QTPATHS}\"
                --qmldir \"${CMAKE_SOURCE_DIR}/client-app-chat/qml\"
                --no-translations
                --dir \"\${_hp2p_deploy_dir}\"
                \"\${_hp2p_deploy_exe}\"
        RESULT_VARIABLE _hp2p_windeployqt_rc
      )
      if(NOT _hp2p_windeployqt_rc EQUAL 0)
        message(FATAL_ERROR \"windeployqt 安装部署失败: \${_hp2p_windeployqt_rc}\")
      endif()
      message(STATUS \"Packaging HP2PChat-Setup.exe from \${_hp2p_deploy_dir}\")
      execute_process(
        COMMAND \"${CMAKE_COMMAND}\"
                \"-DHP2P_ISCC=${HP2P_ISCC}\"
                \"-DHP2P_ISS=${CMAKE_SOURCE_DIR}/client-app-chat/windows/HP2PChat.iss\"
                \"-DHP2P_ICON=${CMAKE_SOURCE_DIR}/client-app-chat/ico/HP2PChat.ico\"
                \"-DHP2P_SOURCE_DIR=\${_hp2p_deploy_dir}\"
                \"-DHP2P_OUTPUT_DIR=\${_hp2p_setup_dir}\"
                -P \"${CMAKE_SOURCE_DIR}/client-app-chat/cmake/package_win.cmake\"
        RESULT_VARIABLE _hp2p_iscc_rc
      )
      if(NOT _hp2p_iscc_rc EQUAL 0)
        message(FATAL_ERROR \"生成 win64 安装包失败: \${_hp2p_iscc_rc}\")
      endif()
    ")
    unset(_hp2p_qt_bin)
  endif()
endif()

if(UNIX AND NOT ANDROID AND NOT APPLE AND TARGET client-app-chat)
  if(NOT HP2P_LINUX_DEPLOY_SCRIPT)
    message(FATAL_ERROR "未生成 Linux Qt 部署脚本")
  endif()
  set(_hp2p_openssl_lib_dir "")
  foreach(_hp2p_ossl_libdir lib64 lib)
    if(EXISTS "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}/libssl.so.4")
      set(_hp2p_openssl_lib_dir "${OPENSSL_ROOT_DIR}/${_hp2p_ossl_libdir}")
      break()
    endif()
  endforeach()
  if(NOT _hp2p_openssl_lib_dir)
    message(FATAL_ERROR "未找到 OpenSSL 运行库: ${OPENSSL_ROOT_DIR}")
  endif()
  # 子目录的 install 脚本先执行，HP2PChat 由本文件稍后装入。
  # 因此在可执行文件装完后，再把 Qt 动态库部署到同一目录。
  install(CODE "
    set(_hp2p_deploy_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/client-app-chat\")
    message(STATUS \"Deploying Qt runtime to \${_hp2p_deploy_dir}\")
    execute_process(
      COMMAND \"${CMAKE_COMMAND}\"
              \"-DHP2P_DEPLOY_SCRIPT=${HP2P_LINUX_DEPLOY_SCRIPT}\"
              \"-DHP2P_DEPLOY_DIR=\${_hp2p_deploy_dir}\"
              \"-DHP2P_QT_QML_DIR=${HP2P_QT_QML_DIR}\"
              \"-DHP2P_OPENSSL_LIB_DIR=${_hp2p_openssl_lib_dir}\"
              -P \"${CMAKE_SOURCE_DIR}/client-app-chat/cmake/deploy_linux.cmake\"
      RESULT_VARIABLE _hp2p_linux_deploy_rc
    )
    if(NOT _hp2p_linux_deploy_rc EQUAL 0)
      message(FATAL_ERROR \"Linux Qt 运行库部署失败: \${_hp2p_linux_deploy_rc}\")
    endif()
    message(STATUS \"Packaging HP2PChat.deb from \${_hp2p_deploy_dir}\")
    execute_process(
      COMMAND \"${CMAKE_COMMAND}\"
              \"-DHP2P_SOURCE_DIR=\${_hp2p_deploy_dir}\"
              \"-DHP2P_OUTPUT_DIR=\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\"
              \"-DHP2P_ICON=${CMAKE_SOURCE_DIR}/client-app-chat/ico/HP2PChat.png\"
              -P \"${CMAKE_SOURCE_DIR}/client-app-chat/cmake/package_linux.cmake\"
      RESULT_VARIABLE _hp2p_linux_pkg_rc
    )
    if(NOT _hp2p_linux_pkg_rc EQUAL 0)
      message(FATAL_ERROR \"生成 HP2PChat.deb 失败: \${_hp2p_linux_pkg_rc}\")
    endif()
  ")
  unset(_hp2p_openssl_lib_dir)
  unset(_hp2p_ossl_libdir)
endif()

if(ANDROID AND TARGET client-app-chat)
  # 放到根目录最后再延期执行，确保 Qt 已经创建 client-app-chat_make_apk。
  function(hp2p_add_sign_apk_target)
    if(NOT TARGET client-app-chat_make_apk)
      message(FATAL_ERROR "未找到 client-app-chat_make_apk，无法签名 APK")
    endif()
    set(_hp2p_android_sdk "${ANDROID_SDK_ROOT}")
    if(NOT _hp2p_android_sdk)
      set(_hp2p_android_sdk "$ENV{ANDROID_SDK_ROOT}")
    endif()
    add_custom_target(hp2p_sign_apk ALL
      COMMAND "${CMAKE_COMMAND}"
              "-DHP2P_APK=${CMAKE_BINARY_DIR}/client-app-chat/android-build/client-app-chat.apk"
              "-DHP2P_KEYSTORE=${CMAKE_SOURCE_DIR}/client-app-chat/android/hp2pchat.keystore"
              "-DHP2P_KEY_ALIAS=hp2pchat"
              "-DHP2P_STOREPASS=123456"
              "-DHP2P_ANDROID_SDK=${_hp2p_android_sdk}"
              -P "${CMAKE_SOURCE_DIR}/client-app-chat/cmake/sign_android_apk.cmake"
      DEPENDS client-app-chat_make_apk
      COMMENT "Sign HP2PChat APK"
      VERBATIM)
  endfunction()
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL hp2p_add_sign_apk_target)
endif()

