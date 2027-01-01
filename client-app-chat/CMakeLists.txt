if(NOT Qt6_DIR AND WIN32 AND EXISTS "D:/ProgramData/Qt/6.12.1/mingw_64")
  list(PREPEND CMAKE_PREFIX_PATH "D:/ProgramData/Qt/6.12.1/mingw_64")
endif()
if(NOT Qt6_DIR AND ANDROID AND EXISTS "$ENV{HOME}/Qt/6.12.1/android_arm64_v8a")
  list(PREPEND CMAKE_PREFIX_PATH "$ENV{HOME}/Qt/6.12.1/android_arm64_v8a")
endif()
if(NOT Qt6_DIR AND UNIX AND NOT ANDROID AND NOT APPLE AND
   EXISTS "$ENV{HOME}/Qt/6.12.1/gcc_64")
  list(PREPEND CMAKE_PREFIX_PATH "$ENV{HOME}/Qt/6.12.1/gcc_64")
endif()

find_package(Qt6 QUIET COMPONENTS Core Gui Widgets Qml Quick QuickControls2 QuickDialogs2 Multimedia)
if(NOT Qt6_FOUND)
  message(STATUS "未找到 Qt 6，跳过 client-app-chat")
  return()
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0002 NEW)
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
    qml/mobile/MobileHomePage.qml
  RESOURCES
    ico/file.ico
    ico/video.ico
    ico/audio.ico
    ico/image.ico
    ico/chat-gray.ico
    ico/chat-green.ico
    ico/chat-dark.ico
    ico/chat-muted.ico
    ico/contacts-gray.ico
    ico/contacts-green.ico
    ico/contacts-dark.ico
    ico/contacts-muted.ico
    ico/groups-gray.ico
    ico/groups-green.ico
    ico/groups-dark.ico
    ico/groups-muted.ico
    ico/lan-gray.ico
    ico/lan-green.ico
    ico/lan-dark.ico
    ico/lan-muted.ico
    ico/settings-gray.ico
    ico/settings-green.ico
    ico/settings-dark.ico
    ico/settings-muted.ico
    ico/close-gray.ico
    ico/close-green.ico
    ico/close-dark.ico
    ico/close-muted.ico
    ico/add-gray.ico
    ico/add-green.ico
    ico/add-dark.ico
    ico/add-muted.ico
    ico/phone-gray.ico
    ico/phone-green.ico
    ico/phone-dark.ico
    ico/phone-muted.ico
    ico/photo-gray.ico
    ico/photo-green.ico
    ico/photo-dark.ico
    ico/photo-muted.ico
    ico/camera-gray.ico
    ico/camera-green.ico
    ico/camera-dark.ico
    ico/camera-muted.ico
    ico/document-gray.ico
    ico/document-green.ico
    ico/document-dark.ico
    ico/document-muted.ico)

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

if(UNIX AND NOT ANDROID AND NOT APPLE)
  set_target_properties(client-app-chat PROPERTIES
    OUTPUT_NAME HP2PChat
    INSTALL_RPATH "$ORIGIN/lib"
    INSTALL_RPATH_USE_LINK_PATH FALSE)
endif()

if(WIN32)
  enable_language(RC)
  set(HP2P_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/ico/HP2PChat.ico")
  if(NOT EXISTS "${HP2P_ICON_FILE}")
    message(FATAL_ERROR "未找到应用图标: ${HP2P_ICON_FILE}")
  endif()
  file(TO_NATIVE_PATH "${HP2P_ICON_FILE}" HP2P_ICON_NATIVE)
  string(REPLACE "\\" "\\\\" HP2P_ICON_RC "${HP2P_ICON_NATIVE}")
  configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/windows/HP2PChat.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat.rc"
    @ONLY)
  set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat.rc"
    APPEND PROPERTY OBJECT_DEPENDS "${HP2P_ICON_FILE}")
  set_target_properties(client-app-chat PROPERTIES
    OUTPUT_NAME HP2PChat
    WIN32_EXECUTABLE TRUE)
  target_sources(client-app-chat PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat.rc")
  target_link_libraries(client-app-chat PRIVATE dwmapi gdi32 shell32 ole32)
endif()

if(APPLE)
  set_target_properties(client-app-chat PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.hp2p.chat"
    MACOSX_BUNDLE_BUNDLE_NAME "HP2PChat")
endif()

if(ANDROID)
  set_target_properties(client-app-chat PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 37
    QT_ANDROID_COMPILE_SDK_VERSION "android-37.0"
    QT_ANDROID_VERSION_NAME "1.0"
    QT_ANDROID_VERSION_CODE 1
    QT_ANDROID_APP_NAME "HP2PChat"
    QT_ANDROID_PACKAGE_NAME "com.hp2p.chat"
    QT_ANDROID_APP_ICON "@mipmap/ic_launcher")
  add_dependencies(client-app-chat client-app-chat-core)
  set_property(TARGET client-app-chat APPEND PROPERTY
    QT_ANDROID_EXTRA_LIBS
      "$<TARGET_FILE:client-app-chat-core>")
  # Qt 的 client-app-chat_make_apk 已经会生成 APK，并加入默认的 all。
  # 不要再对同一个 APK 文件建目标，否则会再跑一次 androiddeployqt，和 Qt 的打包抢同一个输出目录。
  # APK 签名放到根目录配置结束之后，那时 Qt 才创建 client-app-chat_make_apk。
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/android-build/client-app-chat.apk"
    DESTINATION client-app-chat
    RENAME HP2PChat.apk)
endif()

if(IOS)
  set_target_properties(client-app-chat PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist")
endif()

if(UNIX AND NOT ANDROID AND NOT APPLE)
  qt_generate_deploy_qml_app_script(
    TARGET client-app-chat
    OUTPUT_SCRIPT _hp2p_linux_deploy_script
    NO_TRANSLATIONS)
  set(HP2P_LINUX_DEPLOY_SCRIPT "${_hp2p_linux_deploy_script}" PARENT_SCOPE)
  get_target_property(_hp2p_qmake Qt6::qmake IMPORTED_LOCATION)
  if(_hp2p_qmake)
    get_filename_component(_hp2p_qt_prefix "${_hp2p_qmake}" DIRECTORY)
    get_filename_component(_hp2p_qt_prefix "${_hp2p_qt_prefix}" DIRECTORY)
    set(HP2P_QT_QML_DIR "${_hp2p_qt_prefix}/qml" PARENT_SCOPE)
  endif()
  unset(_hp2p_linux_deploy_script)
  unset(_hp2p_qmake)
  unset(_hp2p_qt_prefix)
endif()


if(WIN32)
  get_target_property(_hp2p_qmake Qt6::qmake IMPORTED_LOCATION)
  if(_hp2p_qmake)
    get_filename_component(_hp2p_qt_bin "${_hp2p_qmake}" DIRECTORY)
    find_program(HP2P_WINDEPLOYQT windeployqt HINTS "${_hp2p_qt_bin}")
  endif()
  find_program(HP2P_ISCC ISCC
    HINTS "D:/Program Files/Inno Setup 7"
    NO_DEFAULT_PATH)
  if(NOT HP2P_WINDEPLOYQT)
    message(FATAL_ERROR "未找到 windeployqt")
  endif()
  if(NOT HP2P_ISCC)
    message(FATAL_ERROR "未找到 Inno Setup 7: D:/Program Files/Inno Setup 7/ISCC.exe")
  endif()
  add_custom_command(TARGET client-app-chat POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:client-app-chat-core>"
            "$<TARGET_FILE_DIR:client-app-chat>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${HP2P_LIBSSL_DLL}"
            "$<TARGET_FILE_DIR:client-app-chat>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${HP2P_LIBCRYPTO_DLL}"
            "$<TARGET_FILE_DIR:client-app-chat>"
    COMMAND "${HP2P_WINDEPLOYQT}"
            --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
            --no-translations
            "$<TARGET_FILE:client-app-chat>"
    COMMENT "Deploy HP2PChat with windeployqt"
    VERBATIM)
  set(_hp2p_setup_exe "$<TARGET_FILE_DIR:client-app-chat>/HP2PChat-Setup.exe")
  add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat-Setup.stamp"
    COMMAND "${CMAKE_COMMAND}"
            "-DHP2P_ISCC=${HP2P_ISCC}"
            "-DHP2P_ISS=${CMAKE_CURRENT_SOURCE_DIR}/windows/HP2PChat.iss"
            "-DHP2P_ICON=${HP2P_ICON_FILE}"
            "-DHP2P_SOURCE_DIR=$<TARGET_FILE_DIR:client-app-chat>"
            "-DHP2P_OUTPUT_DIR=$<TARGET_FILE_DIR:client-app-chat>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/package_win.cmake"
    COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat-Setup.stamp"
    DEPENDS client-app-chat
            "${HP2P_ICON_FILE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/windows/HP2PChat.iss"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/package_win.cmake"
    COMMENT "Package HP2PChat-Setup.exe with Inno Setup 7"
    VERBATIM)
  add_custom_target(hp2p_package_win ALL
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/HP2PChat-Setup.stamp")
  unset(_hp2p_setup_exe)
  unset(_hp2p_qmake)
  unset(_hp2p_qt_bin)
endif()
