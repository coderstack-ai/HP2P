cmake_minimum_required(VERSION 3.21)

if(NOT HP2P_APK OR NOT EXISTS "${HP2P_APK}")
  message(FATAL_ERROR "未找到待签名的 APK: ${HP2P_APK}")
endif()
if(NOT HP2P_KEYSTORE OR NOT EXISTS "${HP2P_KEYSTORE}")
  message(FATAL_ERROR "未找到签名证书: ${HP2P_KEYSTORE}")
endif()
if(NOT HP2P_KEY_ALIAS)
  message(FATAL_ERROR "未指定签名别名")
endif()
if(NOT HP2P_STOREPASS)
  message(FATAL_ERROR "未指定签名证书密码")
endif()

set(_hp2p_sdk "")
if(HP2P_ANDROID_SDK)
  set(_hp2p_sdk "${HP2P_ANDROID_SDK}")
elseif(DEFINED ENV{ANDROID_SDK_ROOT} AND NOT "$ENV{ANDROID_SDK_ROOT}" STREQUAL "")
  set(_hp2p_sdk "$ENV{ANDROID_SDK_ROOT}")
elseif(DEFINED ENV{ANDROID_HOME} AND NOT "$ENV{ANDROID_HOME}" STREQUAL "")
  set(_hp2p_sdk "$ENV{ANDROID_HOME}")
endif()
if(NOT _hp2p_sdk OR NOT EXISTS "${_hp2p_sdk}/build-tools")
  message(FATAL_ERROR "未找到 Android SDK build-tools: ${_hp2p_sdk}")
endif()

file(GLOB _hp2p_build_tools LIST_DIRECTORIES true "${_hp2p_sdk}/build-tools/*")
list(SORT _hp2p_build_tools COMPARE NATURAL ORDER DESCENDING)
set(_hp2p_apksigner "")
set(_hp2p_zipalign "")
foreach(_hp2p_dir IN LISTS _hp2p_build_tools)
  if(EXISTS "${_hp2p_dir}/apksigner" AND EXISTS "${_hp2p_dir}/zipalign")
    set(_hp2p_apksigner "${_hp2p_dir}/apksigner")
    set(_hp2p_zipalign "${_hp2p_dir}/zipalign")
    break()
  endif()
endforeach()
if(NOT _hp2p_apksigner)
  message(FATAL_ERROR "未找到 apksigner 或 zipalign")
endif()

set(_hp2p_aligned "${HP2P_APK}.aligned")
set(_hp2p_signed "${HP2P_APK}.signed")
file(REMOVE "${_hp2p_aligned}" "${_hp2p_signed}")

execute_process(
  COMMAND "${_hp2p_zipalign}" -f -p 4 "${HP2P_APK}" "${_hp2p_aligned}"
  RESULT_VARIABLE _hp2p_align_rc
  ERROR_VARIABLE _hp2p_align_err)
if(NOT _hp2p_align_rc EQUAL 0)
  message(FATAL_ERROR "zipalign 失败: ${_hp2p_align_err}")
endif()

set(_hp2p_keypass "${HP2P_STOREPASS}")
if(HP2P_KEYPASS)
  set(_hp2p_keypass "${HP2P_KEYPASS}")
endif()

execute_process(
  COMMAND "${_hp2p_apksigner}" sign
          --ks "${HP2P_KEYSTORE}"
          --ks-key-alias "${HP2P_KEY_ALIAS}"
          --ks-pass "pass:${HP2P_STOREPASS}"
          --key-pass "pass:${_hp2p_keypass}"
          --out "${_hp2p_signed}"
          "${_hp2p_aligned}"
  RESULT_VARIABLE _hp2p_sign_rc
  ERROR_VARIABLE _hp2p_sign_err)
if(NOT _hp2p_sign_rc EQUAL 0)
  file(REMOVE "${_hp2p_aligned}" "${_hp2p_signed}")
  message(FATAL_ERROR "APK 签名失败: ${_hp2p_sign_err}")
endif()

execute_process(
  COMMAND "${_hp2p_apksigner}" verify "${_hp2p_signed}"
  RESULT_VARIABLE _hp2p_verify_rc
  ERROR_VARIABLE _hp2p_verify_err)
if(NOT _hp2p_verify_rc EQUAL 0)
  file(REMOVE "${_hp2p_aligned}" "${_hp2p_signed}")
  message(FATAL_ERROR "APK 签名校验失败: ${_hp2p_verify_err}")
endif()

file(RENAME "${_hp2p_signed}" "${HP2P_APK}")
file(REMOVE "${_hp2p_aligned}")
message(STATUS "已签名 APK: ${HP2P_APK}")
