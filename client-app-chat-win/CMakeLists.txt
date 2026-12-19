if(NOT WIN32)
  return()
endif()

find_program(DOTNET_EXE dotnet)
if(NOT DOTNET_EXE)
  message(STATUS "未找到 dotnet，跳过 client-app-chat-win")
  return()
endif()

add_custom_target(client-app-chat-win ALL
  COMMAND "${DOTNET_EXE}" build "${CMAKE_CURRENT_SOURCE_DIR}/client-app-chat-win.csproj"
          -c Release --nologo
  DEPENDS client-app-chat-core
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  VERBATIM)
