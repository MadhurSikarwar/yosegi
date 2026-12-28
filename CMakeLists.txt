cmake_minimum_required(VERSION 3.22)
project(Yosegi VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no separate runtime to install

if(MSVC)
    add_link_options(/Brepro) # no time of building in the programs. More of that below
endif()

# Other ways to build, for finding mistakes. Each needs a build folder of its own.
option(YOSEGI_ASAN "Stop at the first access outside of memory (AddressSanitizer)" OFF)
option(YOSEGI_UBSAN "Stop at the first undefined operation. Needs clang-cl" OFF)
option(YOSEGI_FUZZ "Build yosegi_fuzz, which reads damaged projects" OFF)
option(YOSEGI_ANALYSE "Let the compiler look for mistakes in Yosegi's own files" OFF)
option(YOSEGI_STRICT "Treat warnings in Yosegi's own files as errors" OFF)
if(YOSEGI_ASAN OR YOSEGI_FUZZ)
    add_compile_options(/fsanitize=address /Zi)
    add_link_options(/INCREMENTAL:NO /DEBUG)
endif()
if(YOSEGI_FUZZ)
    add_compile_options(/fsanitize=fuzzer)
endif()
if(YOSEGI_UBSAN)
    # What is left out is said in the list, with the reason. UBSAN_OPTIONS=halt_on_error=1 stops at the first find.
    add_compile_options(-fsanitize=undefined -fno-sanitize=vptr,function "-fsanitize-ignorelist=${CMAKE_SOURCE_DIR}/tests/ubsan-ignore.txt")
endif()

# Uses a local JUCE checkout when JUCE_DIR is set, otherwise fetches the pinned release.
set(JUCE_VERSION 9.0.7)
if(DEFINED ENV{JUCE_DIR} AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_JUCE)
    set(FETCHCONTENT_SOURCE_DIR_JUCE "$ENV{JUCE_DIR}")
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a) # the commit of that release, because a tag can be moved
FetchContent_MakeAvailable(JUCE)

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    # The same source gives the same programs, in whatever folder and whenever it is built: no dates, and short names in the place of the folders. The compiler and the Windows SDK still have to be the same.
    add_compile_options(/Brepro /experimental:deterministic /wd5048)
    foreach(at "${juce_SOURCE_DIR}=juce" "${CMAKE_BINARY_DIR}=build" "${CMAKE_SOURCE_DIR}=yosegi")
        string(REPLACE "/" "\\" at "${at}")
        add_compile_options("/pathmap:${at}")
    endforeach()
endif()

add_library(yosegi_options INTERFACE)
target_compile_definitions(yosegi_options INTERFACE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1 JUCE_ASIO=1 JUCE_WASAPI=1 JUCE_MODAL_LOOPS_PERMITTED=0 NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(yosegi_options INTERFACE /W4 /utf-8 /wd4100 /wd4458 /wd4244 /wd4267)
endif()

add_library(yosegi_checks INTERFACE)
if(MSVC AND YOSEGI_STRICT)
    target_compile_options(yosegi_checks INTERFACE /WX)
endif()
if(MSVC AND YOSEGI_ANALYSE)
    # What comes from JUCE and Windows is not looked at.
    # Nor at three kinds that are a matter of style here, or false for functions within functions: 6336, 6262 and 28020.
    target_compile_options(yosegi_checks INTERFACE /wd6336 /wd6262 /wd28020 /analyze /analyze:external- /external:W0 /external:anglebrackets /external:I "${FETCHCONTENT_SOURCE_DIR_JUCE}")
endif()

# JUCE is compiled once and shared by the app and the tests.
add_library(yosegi_juce STATIC)
target_link_libraries(yosegi_juce
    PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra
    PUBLIC yosegi_options juce::juce_recommended_config_flags)
target_compile_definitions(yosegi_juce
    PUBLIC JUCE_STANDALONE_APPLICATION=1 INTERFACE $<TARGET_PROPERTY:yosegi_juce,COMPILE_DEFINITIONS>)
target_include_directories(yosegi_juce INTERFACE $<TARGET_PROPERTY:yosegi_juce,INCLUDE_DIRECTORIES>)
set_target_properties(yosegi_juce PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Everything that is not user interface, so it can be tested on its own.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp)
add_library(yosegi_core STATIC ${CORE_SOURCES})
target_include_directories(yosegi_core PUBLIC src)
target_link_libraries(yosegi_core PUBLIC yosegi_juce bcrypt advapi32 userenv PRIVATE yosegi_checks)
target_precompile_headers(yosegi_core PRIVATE src/core/Juce.h)

juce_add_binary_data(yosegi_assets SOURCES
    assets/fonts/IBMPlexSansCondensed-Regular.ttf assets/fonts/IBMPlexSansCondensed-Medium.ttf assets/fonts/IBMPlexSansCondensed-SemiBold.ttf assets/icon.png)

# The interface, as a library so that the window tests can drive it.
file(GLOB APP_SOURCES CONFIGURE_DEPENDS src/app/*.cpp)
list(FILTER APP_SOURCES EXCLUDE REGEX "Main\\.cpp$")
add_library(yosegi_app STATIC ${APP_SOURCES})
target_link_libraries(yosegi_app PUBLIC yosegi_core yosegi_assets PRIVATE yosegi_checks)
target_compile_definitions(yosegi_app PUBLIC YOSEGI_VERSION="${PROJECT_VERSION}")
target_precompile_headers(yosegi_app PRIVATE src/app/Look.h)

juce_add_gui_app(Yosegi PRODUCT_NAME "Yosegi" COMPANY_NAME "Yosegi" COMPANY_COPYRIGHT "Copyright (C) 2026 Madhur Sikarwar. AGPL-3.0-only" VERSION ${PROJECT_VERSION} ICON_BIG assets/icon.png
    DOCUMENT_EXTENSIONS yosegi MICROPHONE_PERMISSION_ENABLED TRUE)
target_sources(Yosegi PRIVATE src/app/Main.cpp)
target_link_libraries(Yosegi PRIVATE yosegi_app)
file(GLOB HELPER_FILES ${CMAKE_SOURCE_DIR}/helper/*.py ${CMAKE_SOURCE_DIR}/helper/*.ps1 ${CMAKE_SOURCE_DIR}/helper/requirements*.txt)
function(put_helper_beside target)
    add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_FILE_DIR:${target}>/helper COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>/helper COMMAND ${CMAKE_COMMAND} -E copy ${HELPER_FILES} $<TARGET_FILE_DIR:${target}>/helper)
endfunction()
put_helper_beside(Yosegi)

# The installer. scripts/package.ps1 adds the program itself to its end.
juce_add_gui_app(YosegiSetup PRODUCT_NAME "YosegiSetup" COMPANY_NAME "Yosegi" COMPANY_COPYRIGHT "Copyright (C) 2026 Madhur Sikarwar. AGPL-3.0-only" VERSION ${PROJECT_VERSION} ICON_BIG assets/icon.png)
target_sources(YosegiSetup PRIVATE src/setup/Setup.cpp)
target_link_libraries(YosegiSetup PRIVATE yosegi_app)

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
juce_add_console_app(yosegi_tests PRODUCT_NAME yosegi_tests)
target_sources(yosegi_tests PRIVATE ${TEST_SOURCES})
target_link_libraries(yosegi_tests PRIVATE yosegi_core)
# Stands in for Python, so that separation can go wrong in every way without PyTorch.
add_executable(yosegi_fake_python tests/fake/python.cpp)
target_compile_features(yosegi_fake_python PRIVATE cxx_std_20)
target_compile_definitions(yosegi_tests PRIVATE YOSEGI_FAKE_PYTHON="$<TARGET_FILE:yosegi_fake_python>")
add_dependencies(yosegi_tests yosegi_fake_python)
put_helper_beside(yosegi_tests)

if(YOSEGI_FUZZ)
    add_executable(yosegi_fuzz tests/fuzz/fuzz.cpp)
    target_link_libraries(yosegi_fuzz PRIVATE yosegi_core)
endif()

# Drives the real interface in a window that stays off the screen.
juce_add_console_app(yosegi_window_tests PRODUCT_NAME yosegi_window_tests)
target_sources(yosegi_window_tests PRIVATE tests/window/window.cpp tests/window/apart.cpp tests/window/held.cpp tests/window/setup.cpp)
target_include_directories(yosegi_window_tests PRIVATE tests)
target_link_libraries(yosegi_window_tests PRIVATE yosegi_app)
if(MSVC)
    target_compile_options(yosegi_window_tests PRIVATE /bigobj)
endif()

# A small effect that halves the level twice and delays by 100 samples, and a small instrument, to test plugin hosting.
juce_add_plugin(yosegi_test_plugin FORMATS VST3 PRODUCT_NAME "Test Attenuator" COMPANY_NAME "Yosegi" PLUGIN_MANUFACTURER_CODE Yosg PLUGIN_CODE Tatt)
juce_add_plugin(yosegi_test_synth FORMATS VST3 PRODUCT_NAME "Test Synth" COMPANY_NAME "Yosegi" PLUGIN_MANUFACTURER_CODE Yosg PLUGIN_CODE Tsyn IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE)
foreach(plugin yosegi_test_plugin yosegi_test_synth)
    target_sources(${plugin} PRIVATE tests/plugin/plugin.cpp)
    target_link_libraries(${plugin} PRIVATE juce::juce_audio_utils yosegi_options juce::juce_recommended_config_flags)
endforeach()
get_target_property(TEST_PLUGIN_FILE yosegi_test_plugin_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
get_target_property(TEST_SYNTH_FILE yosegi_test_synth_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
target_compile_definitions(yosegi_window_tests PRIVATE YOSEGI_TEST_PLUGIN="${TEST_PLUGIN_FILE}" YOSEGI_TEST_SYNTH="${TEST_SYNTH_FILE}" YOSEGI_FAKE_PYTHON="$<TARGET_FILE:yosegi_fake_python>")
add_dependencies(yosegi_window_tests yosegi_test_plugin_VST3 yosegi_test_synth_VST3 yosegi_fake_python)
put_helper_beside(yosegi_window_tests)
