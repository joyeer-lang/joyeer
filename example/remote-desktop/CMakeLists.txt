cmake_minimum_required(VERSION 3.20)
project(JoyeerRemoteDesktopMacOS LANGUAGES NONE)

if(APPLE)
    # All macOS HAL (ScreenCaptureKit, VideoToolbox, CGVirtualDisplay, NSCursor,
    # NSPasteboard) and RDP TLS (OpenSSL 3 STARTTLS + X.509 v3 cert generation)
    # logic is written in 100% pure Joyeer (zero C/Objective-C source files).
    # Only static OpenSSL 3 archives (libssl.a + libcrypto.a) are bundled here
    # so `fern build`/`fern test` links self-contained without host dylib paths.
    find_library(JOYEER_OPENSSL_SSL_ARCHIVE NAMES libssl.a
        HINTS /opt/homebrew/opt/openssl@3/lib /usr/local/opt/openssl@3/lib)
    find_library(JOYEER_OPENSSL_CRYPTO_ARCHIVE NAMES libcrypto.a
        HINTS /opt/homebrew/opt/openssl@3/lib /usr/local/opt/openssl@3/lib)
    if(JOYEER_OPENSSL_SSL_ARCHIVE AND JOYEER_OPENSSL_CRYPTO_ARCHIVE)
        set(JOYEER_RDP_TLS_ARCHIVE
            "${CMAKE_CURRENT_SOURCE_DIR}/rdp/tls/native/libJoyeerRemoteDesktopTls.a")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/rdp/tls/native")
        add_custom_command(
            OUTPUT "${JOYEER_RDP_TLS_ARCHIVE}"
            COMMAND /usr/bin/libtool -static -o "${JOYEER_RDP_TLS_ARCHIVE}"
                "${JOYEER_OPENSSL_SSL_ARCHIVE}"
                "${JOYEER_OPENSSL_CRYPTO_ARCHIVE}"
            DEPENDS "${JOYEER_OPENSSL_SSL_ARCHIVE}" "${JOYEER_OPENSSL_CRYPTO_ARCHIVE}"
            COMMENT "Bundling pure OpenSSL 3 archive libJoyeerRemoteDesktopTls.a (zero C sources)")
        add_custom_target(JoyeerRemoteDesktopTls ALL DEPENDS "${JOYEER_RDP_TLS_ARCHIVE}")

        find_program(JOYEER_FERN NAMES fern HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../../out/build/macos-release/bin")
        if(JOYEER_FERN)
            set(app "${CMAKE_CURRENT_BINARY_DIR}/Joyeer Remote Desktop.app")
            add_custom_target(JoyeerRemoteDesktopApp
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${app}/Contents/MacOS" "${app}/Contents/Resources"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/rdp/server/Info.plist" "${app}/Contents/Info.plist"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/rdp/server/AppIcon.icns" "${app}/Contents/Resources/AppIcon.icns"
                COMMAND "${JOYEER_FERN}" build --release
                    --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/rdp/server/project.toml"
                    --bin-dir "${app}/Contents/MacOS"
                COMMAND /usr/bin/codesign --force --sign - "${app}"
                DEPENDS JoyeerRemoteDesktopTls
                COMMENT "Building Joyeer Remote Desktop.app"
                VERBATIM)
        else()
            message(STATUS "Set JOYEER_FERN to a fern executable to build JoyeerRemoteDesktopApp.")
        endif()
    else()
        message(WARNING "OpenSSL 3 static archives not found; skipping JoyeerRemoteDesktopTls.")
    endif()
else()
    message(STATUS "Joyeer macOS RDP Server native HALs are macOS-only (connect from Windows mstsc.exe).")
endif()

