if(WIN32)
    return()
endif()

if(APPLE)
    enable_language(OBJC)
    add_library(JoyeerHttp STATIC
        native/http_macos.m)
    # -fmodules emits Mach-O LC_LINKER_OPTION for Foundation so ld64.lld resolves it
    # automatically only for executables that import Http.
    target_compile_options(JoyeerHttp PRIVATE -fmodules -fno-objc-arc)
    target_link_libraries(JoyeerHttp INTERFACE "-framework Foundation")
    set(http_native_platform_toml "")
else()
    add_library(JoyeerHttp STATIC
        native/http_linux.c)
    set(http_native_platform_toml "\n[native.linux]\nlibs = ['dl', 'pthread']\n")
endif()

target_include_directories(JoyeerHttp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native")

set(package "${CMAKE_CURRENT_BINARY_DIR}/package/$<CONFIG>")
set_target_properties(JoyeerHttp PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    ARCHIVE_OUTPUT_DIRECTORY "${package}/Http/native"
    JOYEER_PACKAGE_DIRECTORY "${package}")

file(GENERATE OUTPUT "${package}/Http/project.toml"
    CONTENT "schema-version = 1\n\n[module]\nname = \"Http\"\nkind = \"source\"\nsources = [\n    \"http.joyeer\",\n    \"http_windows.joyeer\",\n    \"http_posix.joyeer\",\n    \"websocket.joyeer\",\n    \"websocket_windows.joyeer\",\n    \"websocket_posix.joyeer\",\n]\ndependencies = [\"Foundation\"]\nnative-bindings = true\nnative-libraries = [\"native/$<TARGET_FILE_NAME:JoyeerHttp>\"]\n\n[native.windows]\nlibs = [\"winhttp\"]\n${http_native_platform_toml}")
