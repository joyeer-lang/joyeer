if(NOT WIN32)
    message(FATAL_ERROR "JOYEER_BUILD_AUDIO currently supports Windows (WASAPI) only.")
endif()

add_library(JoyeerAudio STATIC
    native/audio_win32.cpp)
target_compile_definitions(JoyeerAudio PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE)
target_include_directories(JoyeerAudio PRIVATE
    "${JOYEER_RUNTIME_INCLUDE_DIR}")
if(MSVC)
    target_compile_options(JoyeerAudio PRIVATE /EHsc)
endif()

set(package "${CMAKE_CURRENT_BINARY_DIR}/package/$<CONFIG>")
set_target_properties(JoyeerAudio PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    MSVC_RUNTIME_LIBRARY MultiThreaded
    ARCHIVE_OUTPUT_DIRECTORY "${package}/Audio/native"
    JOYEER_PACKAGE_DIRECTORY "${package}")

file(GENERATE OUTPUT "${package}/Audio/audio.joyeer"
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/audio.joyeer")
file(GENERATE OUTPUT "${package}/Audio/licenses/Joyeer-LICENSE"
    INPUT "${JOYEER_SOURCE_DIR}/LICENSE")
file(GENERATE OUTPUT "${package}/Audio/project.toml"
    CONTENT "schema-version = 1\n[module]\nname = 'Audio'\nkind = 'source'\nsources = ['audio.joyeer']\ndependencies = []\nnative-bindings = true\nnative-libraries = ['native/$<TARGET_FILE_NAME:JoyeerAudio>']\n\n[native.windows]\nlibs = ['ole32', 'avrt']\n")
