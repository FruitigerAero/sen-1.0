cmake_minimum_required(VERSION 3.22)
project(sen VERSION 1.3.1 LANGUAGES CXX)
option(BUILD_TESTING "Build unit tests" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-ffunction-sections -fdata-sections -fstack-protector-strong)
    if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
        add_compile_options(-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2)
    endif()
    add_link_options(-Wl,--gc-sections)
endif()

if(NOT "$ENV{SEN_EMULATED}" STREQUAL "1"
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
   AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT sen_ipo_ok)
    if(sen_ipo_ok)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endif()

# Qt 6.5+ is required for QtQuick.Effects (MultiEffect).
find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    Network
    DBus
    Svg
    Sql
    WebSockets
    Multimedia
    Concurrent
)
qt_standard_project_setup()

find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LZMA REQUIRED liblzma)
pkg_check_modules(ZSTD QUIET IMPORTED_TARGET libzstd)
if(ZSTD_FOUND)
    add_compile_definitions(SEN_HAVE_SYSTEM_ZSTD)
    set(SEN_ZSTD_TARGET PkgConfig::ZSTD)
else()
    set(SEN_ZSTD_TARGET "")
endif()

include(CheckIncludeFileCXX)
check_include_file_cxx(wels/codec_api.h SEN_HAVE_OPENH264)
if(SEN_HAVE_OPENH264)
    add_compile_definitions(SEN_HAVE_OPENH264)
else()
    message(WARNING "OpenH264 headers (wels/codec_api.h) not found: call video will be unavailable")
endif()

include(GNUInstallDirs)

set(SEN_SOURCES
    src/main.cpp
    src/core/crypto/db_cross.h
    src/core/crypto/db_cross.cpp
    src/core/fs/file_utils.h
    src/core/fs/file_utils.cpp
    src/core/media/media_utils.h
    src/core/media/media_utils.cpp
    src/core/call/zcall_engine.h
    src/core/call/zcall_engine.cpp
    src/core/call/call_bridge.h
    src/core/call/camera_sender.h
    src/core/call/call_bridge.cpp
    src/core/call/camera_sender.cpp
    src/core/call/h264_codec.h
    src/core/call/h264_codec.cpp
    src/core/call/peer_video.h
    src/core/call/peer_video.cpp
    src/core/platform/desktop_notifications.h
    src/core/platform/desktop_notifications.cpp
    src/core/platform/single_instance.h
    src/core/platform/single_instance.cpp
    src/core/network/message_scheduler.h
    src/core/network/message_scheduler.cpp
    src/core/media/voice_recorder.h
    src/core/media/voice_recorder.cpp
    src/core/platform/shortcut_map.h
    src/core/platform/shortcut_map.cpp
    src/core/platform/wheel_boost.h
    src/core/platform/wheel_boost.cpp
    src/core/platform/middle_autoscroll.h
    src/core/platform/middle_autoscroll.cpp
    src/core/platform/app_lock.h
    src/core/platform/app_lock.cpp
    src/core/platform/storage_manager.h
    src/core/platform/storage_manager.cpp
    src/core/platform/private_temp.h
    src/core/platform/private_temp.cpp
    src/core/network/group_admin.h
    src/core/network/error_catalog.h
    src/core/network/error_catalog.cpp
    src/core/network/group_admin.cpp
    src/core/network/label_manager.h
    src/core/network/label_manager.cpp
    src/core/network/sticker_store.h
    src/core/network/sticker_store.cpp
    src/core/network/gif_store.cpp
    src/core/network/pin_board.h
    src/core/models/message_search_model.h
    src/core/network/pin_board.cpp
    src/core/models/message_search_model.cpp
    src/core/models/emoji_catalog.h
    src/core/models/emoji_catalog.cpp
    src/core/models/custom_emoji_store.h
    src/core/models/custom_emoji_store.cpp
    src/core/models/rich_composer.h
    src/core/models/rich_composer.cpp
    src/core/sync/mobile_history_sync.cpp
    src/core/sync/v2/sync_v2_crypto.cpp
    src/core/sync/v2/sync_v2_frames.cpp
    src/core/offline/offline_store.h
    src/core/offline/offline_store.cpp
    src/core/network/api_config.h
    src/core/network/api_config.cpp
    src/core/network/rust_config.h
    src/core/network/rust_config.cpp
    src/core/network/zalo_api_client.h
    src/core/network/zalo_api_client.cpp
    src/core/network/zalo_crypto.h
    src/core/network/zalo_crypto.cpp
    src/core/network/zalo_session.h
    src/core/network/zalo_session.cpp
    src/core/network/zalo_session_upload.cpp
    src/core/network/zalo_client.h
    src/core/network/zalo_client.cpp
    src/core/network/zalo_client_messages.cpp
    src/core/network/zalo_client_cache.cpp
    src/core/network/zalo_client_media.cpp
    src/core/network/zalo_client_profile.cpp
    src/core/network/zalo_client_social.cpp
    src/core/network/qrcodegen.hpp
    src/core/network/qrcodegen.cpp
    src/core/models/conversation_model.h
    src/core/models/conversation_model.cpp
    src/core/models/message_model.h
    src/core/models/message_model.cpp
    src/core/models/contact_model.h
    src/core/models/contact_model.cpp
    src/core/platform/theme_manager.h
    src/core/platform/theme_manager.cpp
    src/core/platform/app_icon.h
    src/core/platform/app_icon.cpp
    src/core/platform/system_tray.h
    src/core/platform/system_tray.cpp
    src/core/platform/avatar_image_provider.h
    src/core/platform/avatar_image_provider.cpp
    src/core/platform/shape_utils.h
    src/core/platform/shape_utils.cpp
    src/core/platform/shape_image_provider.h
    src/core/platform/shape_image_provider.cpp
    src/core/platform/video_surface.h
    src/core/platform/video_surface.cpp
    src/core/platform/icon_image_provider.h
    src/core/platform/icon_image_provider.cpp
    src/core/platform/render_profile.cpp
    src/core/platform/dependency_report.cpp
    src/core/platform/multimedia_support.cpp
    src/core/platform/app_updater.cpp
    src/core/platform/file_picker.h
    src/core/platform/file_picker.cpp
    src/core/platform/browser_session_reader.h
    src/core/platform/browser_session_reader.cpp
    src/core/platform/secret_store.h
    src/core/platform/secret_store.cpp
    src/core/platform/qml_singletons.h
    src/core/platform/sound_engine.h
    src/core/platform/sound_engine.cpp
)

# Staged Rust core (optional): builds libchatplus_core and places it beside the
# executable. Qt keeps working without it via the built-in C++ fallback.
find_program(CARGO_EXECUTABLE cargo)
set(SEN_RUST_DIR "${CMAKE_SOURCE_DIR}/../chatplus-rust")
if(CARGO_EXECUTABLE AND EXISTS "${SEN_RUST_DIR}/Cargo.toml")
    add_custom_target(chatplus_rust_core ALL
        COMMAND ${CARGO_EXECUTABLE} build --release --manifest-path "${SEN_RUST_DIR}/Cargo.toml"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SEN_RUST_DIR}/target/release/libchatplus_core.so" "${CMAKE_CURRENT_BINARY_DIR}/libchatplus_core.so"
        BYPRODUCTS "${SEN_RUST_DIR}/target/release/libchatplus_core.so" "${CMAKE_CURRENT_BINARY_DIR}/libchatplus_core.so"
        COMMENT "Building Rust core")
endif()

qt_add_executable(sen ${SEN_SOURCES})
if(TARGET chatplus_rust_core)
    add_dependencies(sen chatplus_rust_core)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(sen PRIVATE $<$<CONFIG:Release>:-Os>)
endif()

set_source_files_properties(src/qml/widgets/Theme.qml src/qml/widgets/I18n.qml src/qml/chat/ImageViewerState.qml
    PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(sen
    URI Sen
    VERSION 1.0
    DEPENDENCIES QtQuick
    QML_FILES
        src/qml/shell/Main.qml
        src/qml/shell/NavigationRail.qml
        src/qml/shell/Sidebar.qml
        src/qml/shell/WelcomeArea.qml
        src/qml/chat/ChatArea.qml
        src/qml/chat/ChatMessageRow.qml
        src/qml/widgets/Theme.qml
        src/qml/views/LoginView.qml
        src/qml/dialogs/SettingsModal.qml
        src/qml/dialogs/UserProfileModal.qml
        src/qml/widgets/ZConfirmDialog.qml
        src/qml/dialogs/AddFriendModal.qml
        src/qml/dialogs/CreateGroupModal.qml
        src/qml/chat/ConversationInfoPanel.qml
        src/qml/chat/EmojiPickerPopup.qml
        src/qml/views/ContactsView.qml
        src/qml/widgets/ZIcon.qml
        src/qml/widgets/ZAvatar.qml
        src/qml/call/CallOverlay.qml
        src/qml/widgets/ZMaskEffect.qml
        src/qml/widgets/ZBlurEffect.qml
        src/qml/chat/ChatJumpDownButton.qml
        src/qml/chat/ChatReactionJumpButton.qml
        src/qml/chat/ChatUnreadBar.qml
        src/qml/chat/ChatPollBlock.qml
        src/qml/shell/LockScreen.qml
        src/qml/widgets/ZButton.qml
        src/qml/widgets/ZTextField.qml
        src/qml/widgets/ZComboBox.qml
        src/qml/chat/SyncPromptDialog.qml
        src/qml/chat/ForwardMessageModal.qml
        src/qml/chat/CreatePollModal.qml
        src/qml/chat/PollVoteDialog.qml
        src/qml/chat/ZVideoView.qml
        src/qml/dialogs/GroupManageModal.qml
        src/qml/dialogs/GroupJoinModal.qml
        src/qml/dialogs/LabelManageModal.qml
        src/qml/widgets/I18n.qml
        src/qml/widgets/ZMenuRow.qml
        src/qml/chat/ImageViewer.qml
        src/qml/chat/ImageViewerState.qml
        src/qml/widgets/ZSwitch.qml
        src/qml/widgets/ZCheckBox.qml
        src/qml/widgets/ZRadio.qml
        src/qml/widgets/ZRoundedImage.qml
        src/qml/widgets/MediaSource.js
        src/qml/widgets/ZSticker.qml
        src/qml/shell/PopupHost.qml
        src/qml/shell/PinDetailHost.qml
        src/qml/shell/AppLinkPopup.qml
        src/qml/shell/HiddenPinPopup.qml
        src/qml/shell/PinMenuHost.qml
        src/qml/views/CloudView.qml
    RESOURCES
        assets/config/api.json
        assets/icons/sen.svg
        assets/icons/presence-pc-dark.svg
        assets/icons/presence-pc-light.svg
        assets/icons/presence-mobile-dark.svg
        assets/icons/presence-mobile-light.svg
        assets/icons/presence-web-dark.svg
        assets/icons/presence-web-light.svg
        assets/icons/pacman.png
)

target_include_directories(sen PRIVATE
    src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media
    src
    src/core
    ${LZMA_INCLUDE_DIRS}
)
target_compile_definitions(sen PRIVATE SEN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    SEN_APP_VERSION="${PROJECT_VERSION}")
if(BUILD_TESTING)
    target_compile_definitions(sen PRIVATE SEN_CALL_BUILD_PATH="$<TARGET_FILE:sen-call>")
endif()
target_precompile_headers(sen PRIVATE src/core/pch.h)

option(SEN_QML_AOT "Compile QML bindings to C++ (ties the binary to the build's Qt minor version)" ON)
if(SEN_QML_AOT)
    set_property(TARGET sen PROPERTY QT_QMLCACHEGEN_ARGUMENTS)
else()
    set_target_properties(sen PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()

target_link_libraries(sen PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
    Qt6::DBus
    Qt6::Svg
    Qt6::Sql
    Qt6::WebSockets
    Qt6::Multimedia
    Qt6::Concurrent
    OpenSSL::Crypto
    ZLIB::ZLIB
    SQLite::SQLite3
    ${LZMA_LIBRARIES}
    ${SEN_ZSTD_TARGET}
    ${CMAKE_DL_LIBS}
)

if(UNIX AND NOT APPLE)
    target_link_options(sen PRIVATE -Wl,--as-needed -Wl,-z,relro,-z,now)
endif()

install(TARGETS sen
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(TARGET chatplus_rust_core)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/libchatplus_core.so"
        DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

set(ZCALL_BUILD_TESTS ${BUILD_TESTING} CACHE BOOL "" FORCE)
add_subdirectory(engines/zcall-cpp)
add_custom_target(sen_call_audio_beside_engine ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:sen-call-audio> $<TARGET_FILE_DIR:sen-call>
    DEPENDS sen-call sen-call-audio
    VERBATIM)

install(TARGETS sen-call sen-call-audio
    RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/sen
)

install(FILES assets/sen.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

install(FILES assets/metainfo/io.github.cpfriend1721994.sen.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
)

install(FILES assets/icons/sen.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
)

foreach(SEN_ICON_SIZE 16 24 32 48 64 128 256 512)
    install(FILES assets/icons/hicolor/${SEN_ICON_SIZE}x${SEN_ICON_SIZE}/apps/sen.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${SEN_ICON_SIZE}x${SEN_ICON_SIZE}/apps
    )
endforeach()

install(FILES assets/fonts/SenEmoji-CBDT.ttf assets/fonts/NotoSans-VF.ttf assets/fonts/NotoSans-OFL.txt
              assets/fonts/Roboto-VF.ttf assets/fonts/Roboto-Italic-VF.ttf assets/fonts/Roboto-OFL.txt
              assets/fonts/GoogleSans-VF.ttf assets/fonts/GoogleSans-OFL.txt
              assets/fonts/BeVietnamPro-Regular.ttf assets/fonts/BeVietnamPro-Medium.ttf
              assets/fonts/BeVietnamPro-SemiBold.ttf assets/fonts/BeVietnamPro-OFL.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/sen/fonts
)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)

    # Keep tests out of the developer's real QSettings/XDG dirs (also covers
    # code touched during static initialization, before initTestCase runs).
    # Test binaries also set this themselves before main() (test_isolation.h)
    # so direct runs stay isolated; ctest's per-test dirs win when set.
    function(sen_test_env name)
        set(env "XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/${name}/config;XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/${name}/data;XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/${name}/cache")
        list(APPEND env ${ARGN})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "${env}")
    endfunction()

    add_executable(test_crypto
        tests/test_crypto.cpp
        src/core/crypto/db_cross.cpp
    )
    target_include_directories(test_crypto PRIVATE src src/core ${LZMA_INCLUDE_DIRS})
    target_link_libraries(test_crypto PRIVATE
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        SQLite::SQLite3
        ${LZMA_LIBRARIES}
        ${SEN_ZSTD_TARGET}
        ${CMAKE_DL_LIBS}
    )
    add_test(NAME test_crypto COMMAND test_crypto)
    sen_test_env(test_crypto)

    add_executable(test_models
        tests/test_models.cpp
        src/core/models/conversation_model.cpp
        src/core/models/message_model.cpp
        src/core/models/contact_model.cpp
        src/core/models/emoji_catalog.cpp
        src/core/network/rust_config.cpp
    )
    target_include_directories(test_models PRIVATE src src/core)
    target_link_libraries(test_models PRIVATE
        Qt6::Core
        Qt6::Qml
        Qt6::Test
    )
    add_test(NAME test_models COMMAND test_models)
    sen_test_env(test_models)

    add_executable(test_protocol
        tests/test_protocol.cpp
        src/core/network/zalo_crypto.cpp
        src/core/network/rust_config.cpp
        src/core/network/api_config.cpp
    )
    target_include_directories(test_protocol PRIVATE src src/core)
    target_link_libraries(test_protocol PRIVATE
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        ZLIB::ZLIB
    )
    qt_add_resources(test_protocol sen_test_api_config PREFIX "/Sen"
        FILES assets/config/api.json)
    add_test(NAME test_protocol COMMAND test_protocol)
    sen_test_env(test_protocol)

    add_executable(test_errors
        tests/test_errors.cpp
        src/core/network/error_catalog.cpp
        src/core/network/rust_config.cpp
    )
    target_include_directories(test_errors PRIVATE src src/core)
    target_link_libraries(test_errors PRIVATE
        Qt6::Core
        Qt6::Test
    )
    add_test(NAME test_errors COMMAND test_errors)
    sen_test_env(test_errors)

    add_executable(test_sync_v2
        tests/test_sync_v2.cpp
        src/core/sync/v2/sync_v2_crypto.cpp
        src/core/sync/v2/sync_v2_frames.cpp
    )
    target_compile_definitions(test_sync_v2 PRIVATE SEN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(test_sync_v2 PRIVATE src src/core)
    target_link_libraries(test_sync_v2 PRIVATE
        Qt6::Core
        Qt6::Test
        OpenSSL::Crypto
        ${SEN_ZSTD_TARGET}
    )
    add_test(NAME test_sync_v2 COMMAND test_sync_v2)
    sen_test_env(test_sync_v2)

    add_executable(test_browser_session
        tests/test_browser_session.cpp
        src/core/platform/browser_session_reader.cpp
    )
    target_include_directories(test_browser_session PRIVATE src src/core)
    target_link_libraries(test_browser_session PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Sql
        Qt6::Test
        OpenSSL::Crypto
    )
    add_test(NAME test_browser_session COMMAND test_browser_session)
    sen_test_env(test_browser_session)

    add_library(sen_test_core OBJECT
        src/core/crypto/db_cross.cpp
        src/core/fs/file_utils.cpp
        src/core/media/media_utils.cpp
        src/core/call/zcall_engine.cpp
        src/core/call/call_bridge.cpp
        src/core/call/camera_sender.cpp
        src/core/call/h264_codec.cpp
        src/core/call/peer_video.cpp
        src/core/platform/desktop_notifications.cpp
        src/core/platform/single_instance.cpp
        src/core/network/message_scheduler.cpp
        src/core/media/voice_recorder.cpp
        src/core/platform/shortcut_map.cpp
        src/core/platform/wheel_boost.cpp
        src/core/platform/middle_autoscroll.cpp
        src/core/platform/app_lock.cpp
        src/core/platform/storage_manager.cpp
        src/core/platform/private_temp.cpp
        src/core/network/error_catalog.h
        src/core/network/error_catalog.cpp
        src/core/network/group_admin.cpp
        src/core/network/label_manager.cpp
        src/core/network/sticker_store.cpp
        src/core/network/gif_store.cpp
        src/core/network/pin_board.cpp
        src/core/models/message_search_model.cpp
        src/core/models/emoji_catalog.cpp
        src/core/models/custom_emoji_store.cpp
        src/core/models/rich_composer.cpp
        src/core/sync/mobile_history_sync.cpp
        src/core/sync/v2/sync_v2_crypto.cpp
        src/core/sync/v2/sync_v2_frames.cpp
        src/core/offline/offline_store.cpp
        src/core/network/rust_config.cpp
        src/core/network/zalo_crypto.cpp
        src/core/network/zalo_session.cpp
        src/core/network/zalo_session_upload.cpp
        src/core/network/api_config.cpp
        src/core/network/zalo_api_client.cpp
        src/core/network/zalo_client.cpp
    src/core/network/zalo_client_messages.cpp
    src/core/network/zalo_client_cache.cpp
    src/core/network/zalo_client_media.cpp
    src/core/network/zalo_client_profile.cpp
    src/core/network/zalo_client_social.cpp
        src/core/network/qrcodegen.cpp
        src/core/models/conversation_model.cpp
        src/core/models/message_model.cpp
        src/core/models/contact_model.cpp
        src/core/platform/theme_manager.cpp
        src/core/platform/browser_session_reader.cpp
        src/core/platform/secret_store.cpp
        src/core/platform/system_tray.cpp
        src/core/platform/sound_engine.cpp
        src/core/platform/render_profile.cpp
        src/core/platform/dependency_report.cpp
        src/core/platform/multimedia_support.cpp
        src/core/platform/app_updater.cpp
        src/core/platform/file_picker.cpp
        src/core/platform/avatar_image_provider.cpp
        src/core/platform/shape_utils.cpp
        src/core/platform/app_icon.cpp
        src/core/platform/shape_image_provider.cpp
        src/core/platform/video_surface.cpp
    )
    target_compile_definitions(sen_test_core PUBLIC SEN_TESTING SEN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        SEN_APP_VERSION="${PROJECT_VERSION}"
        SEN_CALL_BUILD_PATH="$<TARGET_FILE:sen-call>")
    target_precompile_headers(sen_test_core PRIVATE src/core/pch.h)
    target_include_directories(sen_test_core PUBLIC . src src/core src/core/models src/core/call src/core/offline src/core/network src/core/platform src/core/media ${LZMA_INCLUDE_DIRS})
    target_link_libraries(sen_test_core PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Network
        Qt6::DBus
        Qt6::Sql
        Qt6::Test
        Qt6::WebSockets
        Qt6::Multimedia
        Qt6::Concurrent
        Qt6::Svg
        OpenSSL::Crypto
        ZLIB::ZLIB
        SQLite::SQLite3
        ${LZMA_LIBRARIES}
        ${SEN_ZSTD_TARGET}
        ${CMAKE_DL_LIBS}
    )

    add_executable(test_e2e
        tests/test_e2e.cpp
        $<TARGET_OBJECTS:sen_test_core>
    )
    target_link_libraries(test_e2e PRIVATE sen_test_core)
    add_test(NAME test_e2e COMMAND test_e2e)
    sen_test_env(test_e2e QT_QPA_PLATFORM=offscreen)

    if(Qt6_VERSION VERSION_LESS 6.5)
        set(SEN_QT_RCC_DIR ${CMAKE_CURRENT_BINARY_DIR}/.rcc)
    else()
        set(SEN_QT_RCC_DIR ${CMAKE_CURRENT_BINARY_DIR}/.qt/rcc)
    endif()
    add_executable(test_system
        tests/test_system.cpp
        $<TARGET_OBJECTS:sen_test_core>
        src/core/platform/icon_image_provider.cpp
        src/core/platform/qml_singletons.h
        ${SEN_QT_RCC_DIR}/qrc_sen_raw_qml_0.cpp
        ${SEN_QT_RCC_DIR}/qrc_qmake_Sen.cpp
        ${CMAKE_CURRENT_BINARY_DIR}/sen_qmltyperegistrations.cpp
    )
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/sen_qmltyperegistrations.cpp PROPERTIES GENERATED TRUE)
    add_dependencies(test_system sen)
    target_link_libraries(test_system PRIVATE sen_test_core)
    add_test(NAME test_system COMMAND test_system)
    sen_test_env(test_system QT_QPA_PLATFORM=offscreen)
    add_executable(test_qml_gates "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_qml_gates.cpp")
    set_target_properties(test_qml_gates PROPERTIES AUTOMOC ON)
    target_link_libraries(test_qml_gates PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
    target_compile_definitions(test_qml_gates PRIVATE
        SEN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        SEN_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}"
        SEN_AOT_MIN=90)
    if(Qt6_VERSION VERSION_GREATER_EQUAL 6.5)
        target_compile_definitions(test_qml_gates PRIVATE SEN_AOT_GATE=1)
    endif()
    add_dependencies(test_qml_gates sen)
    add_test(NAME qml_style_lint COMMAND test_qml_gates qmlStyle)
    sen_test_env(qml_style_lint)
    add_test(NAME qml_aot_coverage COMMAND test_qml_gates qmlAotCoverage)
    sen_test_env(qml_aot_coverage)
    add_test(NAME cpp_invariants COMMAND test_qml_gates cppInvariants)
    sen_test_env(cpp_invariants)
    add_test(NAME ui_visual_diff COMMAND test_qml_gates uiVisualDiff)
    sen_test_env(ui_visual_diff)

    # Debug flags read outside main() must still be registered with the parser, or the app exits on start.
    add_test(NAME cli_accepts_force_sync_v2 COMMAND sen --force-sync-v2 --version)
    sen_test_env(cli_accepts_force_sync_v2)
    set_tests_properties(cli_accepts_force_sync_v2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

