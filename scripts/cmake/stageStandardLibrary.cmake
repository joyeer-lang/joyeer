# Stage the standard modules and lib/index.toml beside the compiler.
#
# Required: DESTINATION (the toolchain's lib directory), LIBRARY_SOURCE
# (lib), VERSION, TARGET, CONFIG. Optional: COMPRESSION_PACKAGE (the
# generated Compression module directory, including its native archive).
foreach(name IN ITEMS DESTINATION LIBRARY_SOURCE VERSION TARGET CONFIG)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "stageStandardLibrary.cmake: ${name} is required")
    endif()
endforeach()

# Remove stale module sources without touching the runtime archive staged in lib/.
file(REMOVE_RECURSE
    "${DESTINATION}/Foundation"
    "${DESTINATION}/System"
    "${DESTINATION}/Http"
    "${DESTINATION}/Benchmark"
    "${DESTINATION}/Compression"
    "${DESTINATION}/UI.PlatformHAL"
    "${DESTINATION}/UI"
    "${DESTINATION}/Audio")
file(MAKE_DIRECTORY "${DESTINATION}")

set(modules "")
foreach(module IN ITEMS Foundation System)
    file(GLOB files RELATIVE "${LIBRARY_SOURCE}/${module}" "${LIBRARY_SOURCE}/${module}/*")
    foreach(file IN LISTS files)
        file(COPY "${LIBRARY_SOURCE}/${module}/${file}" DESTINATION "${DESTINATION}/${module}")
    endforeach()
    list(APPEND modules "${module}")
endforeach()

if(DEFINED HTTP_PACKAGE AND NOT HTTP_PACKAGE STREQUAL "")
    file(GLOB http_sources RELATIVE "${LIBRARY_SOURCE}/Http" "${LIBRARY_SOURCE}/Http/*.joyeer")
    foreach(file IN LISTS http_sources)
        file(COPY "${LIBRARY_SOURCE}/Http/${file}" DESTINATION "${DESTINATION}/Http")
    endforeach()
    file(COPY "${HTTP_PACKAGE}/project.toml" DESTINATION "${DESTINATION}/Http")
    if(EXISTS "${HTTP_PACKAGE}/native")
        file(COPY "${HTTP_PACKAGE}/native" DESTINATION "${DESTINATION}/Http")
    endif()
else()
    file(GLOB http_files RELATIVE "${LIBRARY_SOURCE}/Http" "${LIBRARY_SOURCE}/Http/*.joyeer" "${LIBRARY_SOURCE}/Http/project.toml")
    foreach(file IN LISTS http_files)
        file(COPY "${LIBRARY_SOURCE}/Http/${file}" DESTINATION "${DESTINATION}/Http")
    endforeach()
endif()
list(APPEND modules Http)

if(DEFINED BENCHMARK_SOURCE AND NOT BENCHMARK_SOURCE STREQUAL "")
    file(GLOB bench_files RELATIVE "${BENCHMARK_SOURCE}" "${BENCHMARK_SOURCE}/*")
    foreach(file IN LISTS bench_files)
        file(COPY "${BENCHMARK_SOURCE}/${file}" DESTINATION "${DESTINATION}/Benchmark")
    endforeach()
    list(APPEND modules Benchmark)
endif()

if(DEFINED COMPRESSION_PACKAGE AND NOT COMPRESSION_PACKAGE STREQUAL "")
    file(COPY "${COMPRESSION_PACKAGE}/" DESTINATION "${DESTINATION}/Compression")
    list(APPEND modules Compression)
endif()

if(DEFINED UI_PACKAGE AND NOT UI_PACKAGE STREQUAL "")
    file(COPY "${UI_PACKAGE}/UI.PlatformHAL/" DESTINATION "${DESTINATION}/UI.PlatformHAL")
    file(COPY "${UI_PACKAGE}/UI/" DESTINATION "${DESTINATION}/UI")
    list(APPEND modules UI.PlatformHAL UI)
endif()

if(DEFINED AUDIO_PACKAGE AND NOT AUDIO_PACKAGE STREQUAL "")
    file(COPY "${AUDIO_PACKAGE}/" DESTINATION "${DESTINATION}/Audio")
    list(APPEND modules Audio)
endif()

list(TRANSFORM modules PREPEND "\"")
list(TRANSFORM modules APPEND "\"")
list(JOIN modules ", " module_list)
string(TOLOWER "${CONFIG}" configuration)
file(WRITE "${DESTINATION}/index.toml"
    "schema-version = 1\n"
    "compiler-version = \"${VERSION}\"\n"
    "target = \"${TARGET}\"\n"
    "configuration = \"${configuration}\"\n"
    "modules = [${module_list}]\n")
