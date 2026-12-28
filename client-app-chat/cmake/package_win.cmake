if(NOT HP2P_ISCC OR NOT HP2P_ISS OR NOT HP2P_SOURCE_DIR OR NOT HP2P_OUTPUT_DIR OR NOT HP2P_ICON)
  message(FATAL_ERROR "打包参数不完整")
endif()
if(NOT EXISTS "${HP2P_ICON}")
  message(FATAL_ERROR "未找到安装包图标: ${HP2P_ICON}")
endif()

file(TO_CMAKE_PATH "${HP2P_SOURCE_DIR}" _hp2p_source_dir)
file(TO_CMAKE_PATH "${HP2P_OUTPUT_DIR}" _hp2p_output_dir)
file(TO_CMAKE_PATH "${HP2P_ISS}" _hp2p_iss)

execute_process(
  COMMAND "${HP2P_ISCC}"
          "/DSourceDir=${_hp2p_source_dir}"
          "/DOutputDir=${_hp2p_output_dir}"
          "${_hp2p_iss}"
  RESULT_VARIABLE _hp2p_iscc_rc
  OUTPUT_VARIABLE _hp2p_iscc_out
  ERROR_VARIABLE _hp2p_iscc_err)

if(NOT _hp2p_iscc_rc EQUAL 0)
  message(FATAL_ERROR "Inno Setup 打包失败:\n${_hp2p_iscc_out}\n${_hp2p_iscc_err}")
endif()

message(STATUS "已生成安装包: ${_hp2p_output_dir}/HP2PChat-Setup.exe")
