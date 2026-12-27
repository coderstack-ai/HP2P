if(NOT Qt6_DIR AND WIN32 AND EXISTS "D:/ProgramData/Qt/6.12.1/mingw_64")
  list(PREPEND CMAKE_PREFIX_PATH "D:/ProgramData/Qt/6.12.1/mingw_64")
endif()

find_package(Qt6 QUIET COMPONENTS Core Gui Widgets Qml Quick QuickControls2 QuickDialogs2 Multimedia)
if(NOT Qt6_FOUND)
  message(STATUS "未找到 Qt 6，跳过 client-app-chat")
  return()
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

qt_add_executable(client-app-chat
  src/main.cc
  src/chat_bridge.cc
  src/chat_bridge.h
  src/call_engine.cc
  src/call_engine.h)

qt_add_qml_module(client-app-chat
  URI Hp2pChat
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/CallOverlay.qml
    qml/desktop/DesktopLoginPage.qml
    qml/desktop/DesktopHomePage.qml
    qml/desktop/NavIcon.qml
    qml/mobile/MobileLoginPage.qml
    qml/mobile/MobileHomePage.qml)

target_include_directories(client-app-chat PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/client-app-chat-core")

target_link_libraries(client-app-chat PRIVATE
  client-app-chat-core
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Qml
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::QuickDialogs2
  Qt6::Multimedia)

if(WIN32)
  set_target_properties(client-app-chat PROPERTIES
    OUTPUT_NAME HP2PChat
    WIN32_EXECUTABLE TRUE)
  target_link_libraries(client-app-chat PRIVATE dwmapi gdi32)
endif()

if(APPLE)
  set_target_properties(client-app-chat PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.hp2p.chat"
    MACOSX_BUNDLE_BUNDLE_NAME "HP2PChat")
endif()

if(ANDROID)
  set_target_properties(client-app-chat PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
  add_dependencies(client-app-chat client-app-chat-core)
  set_property(TARGET client-app-chat APPEND PROPERTY
    QT_ANDROID_EXTRA_LIBS
      "$<TARGET_FILE:client-app-chat-core>")
endif()

if(IOS)
  set_target_properties(client-app-chat PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist")
endif()

if(WIN32)
  get_target_property(_hp2p_qmake Qt6::qmake IMPORTED_LOCATION)
  if(_hp2p_qmake)
    get_filename_component(_hp2p_qt_bin "${_hp2p_qmake}" DIRECTORY)
    find_program(HP2P_WINDEPLOYQT windeployqt HINTS "${_hp2p_qt_bin}")
  endif()
  add_custom_command(TARGET client-app-chat POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:client-app-chat-core>"
            "$<TARGET_FILE_DIR:client-app-chat>"
    VERBATIM)
  if(HP2P_WINDEPLOYQT)
    add_custom_command(TARGET client-app-chat POST_BUILD
      COMMAND "${HP2P_WINDEPLOYQT}"
              --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
              --no-translations
              "$<TARGET_FILE:client-app-chat>"
      VERBATIM)
  endif()
  unset(_hp2p_qmake)
  unset(_hp2p_qt_bin)
endif()
