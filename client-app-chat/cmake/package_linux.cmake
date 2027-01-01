cmake_minimum_required(VERSION 3.21)

if(NOT HP2P_SOURCE_DIR OR NOT HP2P_OUTPUT_DIR OR NOT HP2P_ICON)
  message(FATAL_ERROR "Linux 打包参数不完整")
endif()
if(NOT EXISTS "${HP2P_SOURCE_DIR}/HP2PChat")
  message(FATAL_ERROR "未找到已安装的 HP2PChat: ${HP2P_SOURCE_DIR}/HP2PChat")
endif()
if(NOT EXISTS "${HP2P_ICON}")
  message(FATAL_ERROR "未找到安装包图标: ${HP2P_ICON}")
endif()

find_program(_hp2p_dpkg_deb dpkg-deb)
find_program(_hp2p_dpkg dpkg)
if(NOT _hp2p_dpkg_deb OR NOT _hp2p_dpkg)
  message(FATAL_ERROR "未找到 dpkg-deb，无法生成 HP2PChat.deb")
endif()

execute_process(
  COMMAND "${_hp2p_dpkg}" --print-architecture
  OUTPUT_VARIABLE _hp2p_deb_arch
  OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE _hp2p_arch_rc)
if(NOT _hp2p_arch_rc EQUAL 0 OR _hp2p_deb_arch STREQUAL "")
  message(FATAL_ERROR "无法识别 Debian 架构")
endif()

set(_hp2p_stage "${HP2P_OUTPUT_DIR}/.hp2pchat-deb")
file(REMOVE_RECURSE "${_hp2p_stage}")
file(MAKE_DIRECTORY
  "${_hp2p_stage}/DEBIAN"
  "${_hp2p_stage}/opt/HP2PChat"
  "${_hp2p_stage}/usr/bin"
  "${_hp2p_stage}/usr/share/applications"
  "${_hp2p_stage}/usr/share/icons/hicolor/256x256/apps")

file(COPY "${HP2P_SOURCE_DIR}/" DESTINATION "${_hp2p_stage}/opt/HP2PChat"
  PATTERN "data" EXCLUDE)
file(INSTALL "${HP2P_ICON}"
  DESTINATION "${_hp2p_stage}/usr/share/icons/hicolor/256x256/apps"
  RENAME HP2PChat.png)

file(WRITE "${_hp2p_stage}/usr/bin/HP2PChat" "#!/bin/sh
exec /opt/HP2PChat/HP2PChat \"$@\"
")
file(CHMOD "${_hp2p_stage}/usr/bin/HP2PChat"
  PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
              GROUP_READ GROUP_EXECUTE
              WORLD_READ WORLD_EXECUTE)

file(WRITE "${_hp2p_stage}/usr/share/applications/HP2PChat.desktop"
"[Desktop Entry]
Type=Application
Name=HP2PChat
Comment=HP2P Chat
Exec=/opt/HP2PChat/HP2PChat
Icon=HP2PChat
Terminal=false
Categories=Network;InstantMessaging;
StartupWMClass=HP2PChat
")

# 只把系统库写进 Depends。Qt 和 OpenSSL 已随包装到 /opt/HP2PChat/lib。
set(_hp2p_shipped_names "")
file(GLOB_RECURSE _hp2p_shipped_files LIST_DIRECTORIES FALSE
  "${_hp2p_stage}/opt/HP2PChat/*")
foreach(_hp2p_shipped_file IN LISTS _hp2p_shipped_files)
  get_filename_component(_hp2p_shipped_name "${_hp2p_shipped_file}" NAME)
  list(APPEND _hp2p_shipped_names "${_hp2p_shipped_name}")
endforeach()

set(_hp2p_needed "")
foreach(_hp2p_elf IN LISTS _hp2p_shipped_files)
  execute_process(
    COMMAND readelf -d "${_hp2p_elf}"
    OUTPUT_VARIABLE _hp2p_readelf_out
    ERROR_QUIET
    RESULT_VARIABLE _hp2p_readelf_rc)
  if(NOT _hp2p_readelf_rc EQUAL 0)
    continue()
  endif()
  string(REPLACE "\n" ";" _hp2p_readelf_lines "${_hp2p_readelf_out}")
  foreach(_hp2p_line IN LISTS _hp2p_readelf_lines)
    if(_hp2p_line MATCHES "NEEDED.*\\[(.+)\\]")
      list(APPEND _hp2p_needed "${CMAKE_MATCH_1}")
    endif()
  endforeach()
endforeach()
list(REMOVE_DUPLICATES _hp2p_needed)

set(_hp2p_depends "")
foreach(_hp2p_soname IN LISTS _hp2p_needed)
  if(_hp2p_soname IN_LIST _hp2p_shipped_names)
    continue()
  endif()
  if(_hp2p_soname MATCHES "^libQt6")
    continue()
  endif()
  execute_process(
    COMMAND "${_hp2p_dpkg}" -S "${_hp2p_soname}"
    OUTPUT_VARIABLE _hp2p_dpkg_out
    ERROR_QUIET
    RESULT_VARIABLE _hp2p_dpkg_rc)
  if(NOT _hp2p_dpkg_rc EQUAL 0)
    continue()
  endif()
  string(REPLACE "\n" ";" _hp2p_dpkg_lines "${_hp2p_dpkg_out}")
  foreach(_hp2p_dpkg_line IN LISTS _hp2p_dpkg_lines)
    if(_hp2p_dpkg_line MATCHES "^([^:]+):")
      set(_hp2p_pkg "${CMAKE_MATCH_1}")
      string(REGEX REPLACE ":.*$" "" _hp2p_pkg "${_hp2p_pkg}")
      if(NOT _hp2p_pkg STREQUAL "" AND NOT _hp2p_pkg IN_LIST _hp2p_depends)
        list(APPEND _hp2p_depends "${_hp2p_pkg}")
      endif()
      break()
    endif()
  endforeach()
endforeach()
list(SORT _hp2p_depends)
list(JOIN _hp2p_depends ", " _hp2p_depends_text)
if(_hp2p_depends_text STREQUAL "")
  set(_hp2p_depends_text "libc6")
endif()

file(WRITE "${_hp2p_stage}/DEBIAN/control"
"Package: hp2pchat
Version: 1.0.0
Section: net
Priority: optional
Architecture: ${_hp2p_deb_arch}
Maintainer: HP2P
Depends: ${_hp2p_depends_text}
Description: HP2PChat
 HP2P instant messaging client.
")

file(WRITE "${_hp2p_stage}/DEBIAN/postinst" "#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -q /usr/share/icons/hicolor || true
fi
")
file(WRITE "${_hp2p_stage}/DEBIAN/postrm" "#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -q /usr/share/icons/hicolor || true
fi
")
file(CHMOD "${_hp2p_stage}/DEBIAN/postinst" "${_hp2p_stage}/DEBIAN/postrm"
  PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
              GROUP_READ GROUP_EXECUTE
              WORLD_READ WORLD_EXECUTE)

set(_hp2p_deb_file "${HP2P_OUTPUT_DIR}/HP2PChat.deb")
file(REMOVE "${_hp2p_deb_file}")
execute_process(
  COMMAND "${_hp2p_dpkg_deb}" --root-owner-group --build "${_hp2p_stage}" "${_hp2p_deb_file}"
  RESULT_VARIABLE _hp2p_deb_rc
  OUTPUT_VARIABLE _hp2p_deb_out
  ERROR_VARIABLE _hp2p_deb_err)
file(REMOVE_RECURSE "${_hp2p_stage}")
if(NOT _hp2p_deb_rc EQUAL 0)
  message(FATAL_ERROR "生成 HP2PChat.deb 失败:\n${_hp2p_deb_out}\n${_hp2p_deb_err}")
endif()

message(STATUS "已生成安装包: ${_hp2p_deb_file}")
