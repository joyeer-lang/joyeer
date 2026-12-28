set(audio_module_args
    "--module-source;Audio=${JOYEER_SOURCE_DIR}/lib/Audio/audio.joyeer;"
    "--runtime-module;Audio;"
    "--link-library;$<TARGET_FILE:JoyeerAudio>;"
    "--link-lib;ole32;"
    "--link-lib;avrt;")

foreach(profile IN ITEMS Debug Optimized)
    if(profile STREQUAL Debug)
        set(flags -O0 ${joyeer_test_native_debug})
    else()
        set(flags -O2 -g0)
    endif()
    add_test(NAME "Audio.Tests${profile}"
        COMMAND "${CMAKE_COMMAND}"
            "-DJOYEER_EXECUTABLE=$<TARGET_FILE:joyeer>"
            "-DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/main.joyeer"
            "-DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/audio-tests-${profile}${CMAKE_EXECUTABLE_SUFFIX}"
            "-DCOMPILER_ARGS=--no-stdlib;--module-name;AudioTests;${audio_module_args}${flags}"
            "-DEXPECTED_OUTPUT=Audio tests passed\n"
            -P "${JOYEER_SOURCE_DIR}/scripts/cmake/verifyNativeExecutable.cmake")
    set_tests_properties("Audio.Tests${profile}" PROPERTIES LABELS "audio;native" TIMEOUT 90)
endforeach()
