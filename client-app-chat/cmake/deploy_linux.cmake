cmake_minimum_required(VERSION 3.21)

if(NOT HP2P_DEPLOY_SCRIPT OR NOT HP2P_DEPLOY_DIR)
  message(FATAL_ERROR "Linux 部署参数不完整")
endif()
if(NOT EXISTS "${HP2P_DEPLOY_DIR}/HP2PChat")
  message(FATAL_ERROR "未找到已安装的 HP2PChat: ${HP2P_DEPLOY_DIR}/HP2PChat")
endif()
if(NOT EXISTS "${HP2P_DEPLOY_SCRIPT}")
  message(FATAL_ERROR "未找到 Qt 部署脚本: ${HP2P_DEPLOY_SCRIPT}")
endif()

# 子目录 install 先执行，此时 HP2PChat 已由根目录装入。
# 把 Qt 运行库部署到应用目录，布局与可执行文件放在同一层。
set(CMAKE_INSTALL_PREFIX "${HP2P_DEPLOY_DIR}")
set(QT_DEPLOY_PREFIX "${HP2P_DEPLOY_DIR}")
set(QT_DEPLOY_BIN_DIR ".")
set(QT_DEPLOY_LIB_DIR "lib")
set(QT_DEPLOY_PLUGINS_DIR "plugins")
set(QT_DEPLOY_QML_DIR "qml")
set(QT_DEPLOY_TRANSLATIONS_DIR "translations")

message(STATUS "Deploying Qt runtime to ${HP2P_DEPLOY_DIR}")
include("${HP2P_DEPLOY_SCRIPT}")

# Qt 的 QML 部署默认只复制 qmldir 和插件。控件样式还需要同目录下的 .qml 文件。
if(HP2P_QT_QML_DIR AND EXISTS "${HP2P_QT_QML_DIR}")
  file(GLOB_RECURSE _hp2p_qml_files LIST_DIRECTORIES FALSE "${HP2P_DEPLOY_DIR}/qml/*")
  set(_hp2p_deployed_qmldirs "")
  foreach(_hp2p_qml_file IN LISTS _hp2p_qml_files)
    get_filename_component(_hp2p_qml_name "${_hp2p_qml_file}" NAME)
    if(_hp2p_qml_name STREQUAL "qmldir")
      list(APPEND _hp2p_deployed_qmldirs "${_hp2p_qml_file}")
    endif()
  endforeach()
  foreach(_hp2p_qmldir IN LISTS _hp2p_deployed_qmldirs)
    get_filename_component(_hp2p_deployed_mod_dir "${_hp2p_qmldir}" DIRECTORY)
    file(RELATIVE_PATH _hp2p_mod_rel "${HP2P_DEPLOY_DIR}/qml" "${_hp2p_deployed_mod_dir}")
    set(_hp2p_src_mod_dir "${HP2P_QT_QML_DIR}/${_hp2p_mod_rel}")
    if(EXISTS "${_hp2p_src_mod_dir}")
      file(COPY "${_hp2p_src_mod_dir}/" DESTINATION "${_hp2p_deployed_mod_dir}")
    endif()
  endforeach()
  unset(_hp2p_qml_files)
  unset(_hp2p_qml_file)
  unset(_hp2p_qml_name)
  unset(_hp2p_deployed_qmldirs)
  unset(_hp2p_qmldir)
  unset(_hp2p_deployed_mod_dir)
  unset(_hp2p_mod_rel)
  unset(_hp2p_src_mod_dir)
endif()

# 复制完整 QML 模块后，插件会带回 Qt 安装目录的 RPATH，需要改回相对路径。
file(GLOB_RECURSE _hp2p_deployed_plugins LIST_DIRECTORIES FALSE
  "${HP2P_DEPLOY_DIR}/qml/*"
  "${HP2P_DEPLOY_DIR}/plugins/*")
foreach(_hp2p_plugin IN LISTS _hp2p_deployed_plugins)
  if(_hp2p_plugin MATCHES "\\.so(\\.[0-9]+)*$")
    get_filename_component(_hp2p_plugin_dir "${_hp2p_plugin}" DIRECTORY)
    file(RELATIVE_PATH _hp2p_rel_lib "${_hp2p_plugin_dir}" "${HP2P_DEPLOY_DIR}/lib")
    file(RPATH_SET
      FILE "${_hp2p_plugin}"
      NEW_RPATH "$ORIGIN/${_hp2p_rel_lib}")
  endif()
endforeach()
unset(_hp2p_deployed_plugins)
unset(_hp2p_plugin)
unset(_hp2p_plugin_dir)
unset(_hp2p_rel_lib)

if(HP2P_OPENSSL_LIB_DIR AND EXISTS "${HP2P_OPENSSL_LIB_DIR}")
  foreach(_hp2p_ossl_name libssl.so.4 libcrypto.so.4)
    if(EXISTS "${HP2P_OPENSSL_LIB_DIR}/${_hp2p_ossl_name}")
      file(INSTALL "${HP2P_OPENSSL_LIB_DIR}/${_hp2p_ossl_name}"
        DESTINATION "${HP2P_DEPLOY_DIR}/lib"
        FOLLOW_SYMLINK_CHAIN)
    endif()
  endforeach()
  unset(_hp2p_ossl_name)
endif()

file(RPATH_SET
  FILE "${HP2P_DEPLOY_DIR}/HP2PChat"
  NEW_RPATH "$ORIGIN/lib")

if(EXISTS "${HP2P_DEPLOY_DIR}/client-app-chat")
  file(REMOVE "${HP2P_DEPLOY_DIR}/client-app-chat")
endif()

message(STATUS "已部署 Linux 运行库: ${HP2P_DEPLOY_DIR}")
