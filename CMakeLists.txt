cmake_minimum_required(VERSION 3.21)
project(SoundButton VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Ubuntu 24.04 官方源提供 Qt 6.4；代码使用的 Widgets/Multimedia API 在该版本已齐备
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Multimedia)

qt_standard_project_setup()

# 依赖 Qt Widgets（界面）与 Multimedia（QAudioSink/QAudioDecoder）
qt_add_executable(soundbutton
    src/main.cpp
    src/LatencyLog.h
    src/SoundLibrary.h src/SoundLibrary.cpp
    src/AudioEngine.h src/AudioEngine.cpp
    src/WaveformView.h src/WaveformView.cpp
    src/WaveformDialog.h src/WaveformDialog.cpp
    src/SoundButtonWidget.h src/SoundButtonWidget.cpp
)

# 仅 Windows 隐藏控制台；Linux/WSL 保留 stderr，便于查看解码与延迟日志
if(WIN32)
    set_target_properties(soundbutton PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_link_libraries(soundbutton PRIVATE Qt6::Widgets Qt6::Multimedia)

# 开发构建也遵守“可执行文件旁 sounds/”的首次导入约定，构建后即可运行
add_custom_command(TARGET soundbutton POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/sounds"
            "$<TARGET_FILE_DIR:soundbutton>/sounds"
)

# 界面素材（QQ emoji 按钮的按下动画帧 + 图钉图标）编进可执行文件，运行时不需要外部素材
qt_add_resources(soundbutton "ui_assets"
    PREFIX "/assets"
    BASE "assets"
    FILES
        assets/button_0.png
        assets/button_1.png
        assets/button_2.png
        assets/button_3.png
        assets/button_4.png
        assets/button_5.png
        assets/button_6.png
        assets/button_7.png
        assets/button_8.png
        assets/button_9.png
        assets/pin.png
        assets/pin_fill.png
)

# Ubuntu 发行版：开发构建仍使用 exe 旁 config.json；安装到 /usr 后自动改用用户配置目录。
# 自带音效安装到只读共享目录，首次导入时再回退到这里（见 SoundLibrary.cpp）。
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(GNUInstallDirs)
    target_compile_definitions(soundbutton PRIVATE
        SOUNDBUTTON_SYSTEM_SOUNDS_DIR="${CMAKE_INSTALL_FULL_DATADIR}/sound-button/sounds"
    )

    install(TARGETS soundbutton RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/sounds/"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/sound-button/sounds")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/sound-button.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/button_0.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
            RENAME "sound-button.png")

    set(CPACK_PACKAGE_NAME "sound-button")
    set(CPACK_PACKAGE_VENDOR "Huy4z")
    set(CPACK_PACKAGE_CONTACT "https://github.com/Huy4z/sound-button")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Huy4z/sound-button")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "点击即播音效的桌面悬浮按钮")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Huy4z")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/Huy4z/sound-button")
    # Qt 的 GUI 平台插件和 Multimedia 解码后端是运行时加载的，不能全靠 shlibdeps 扫描。
    # Ubuntu 24.04 的 QAudioDecoder 走 GStreamer；显式带入 playbin、常见编解码器与 PulseAudio 插件。
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins, libqt6multimedia6, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, gstreamer1.0-plugins-ugly, gstreamer1.0-libav, gstreamer1.0-pulseaudio")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    include(CPack)
endif()
