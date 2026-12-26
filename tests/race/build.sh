#!/bin/bash
# Builds and runs the engine with a sanitizer on Linux. Usage: tests/race/build.sh JUCE_FOLDER OUTPUT_FOLDER [thread|undefined|address|none] [SECONDS]
# Needs g++ or clang++ and nothing else, because the engine uses only the parts of JUCE that need no window.
set -e
out="$2"; kind="${3:-thread}"; seconds="${4:-15}"; cxx="${CXX:-g++}"; mkdir -p "$out"
# Through links, so that a space in either folder does no harm.
ln -sfn "$(cd "$(dirname "$0")/../.." && pwd)" "$out/yosegi"; ln -sfn "$1/modules" "$out/juce"; here="$out/yosegi"; juce="$out/juce"
checks="-fsanitize=$kind"; [ "$kind" = none ] && checks=""
flags="-std=c++20 -O1 -g $checks -fno-omit-frame-pointer -w -I$juce -I$here/src -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -DNDEBUG=1 -DJUCE_USE_FLAC=0 -DJUCE_USE_OGGVORBIS=0 -DJUCE_USE_OPUS=0"
[ "$kind" = undefined ] && flags="$flags -fno-sanitize-recover=undefined"
files="$juce/juce_core/juce_core.cpp $juce/juce_core/juce_core_CompilationTime.cpp $juce/juce_core/juce_core_zlib.c $juce/juce_audio_basics/juce_audio_basics.cpp $juce/juce_audio_formats/juce_audio_formats.cpp"
for f in Engine Fx Player Pcm Automation Edit Tempo Midi Model Room Repair Pitch Amp Synth Loudness Filters; do files="$files $here/src/core/$f.cpp"; done
for f in $files "$here/tests/race/race.cpp" "$here/tests/race/rest.cpp"; do echo "$( [ "${f%.c}" = "$f" ] && echo "$cxx $flags" || echo "${CC:-gcc} ${flags/-std=c++20/}") -c '$f' -o '$out/$(basename "${f%.*}").o'"; done | xargs -P "$(nproc)" -d '\n' -n 1 bash -c
$cxx $checks "$out"/*.o -o "$out/race" -lpthread -ldl -lrt
TSAN_OPTIONS="halt_on_error=0 second_deadlock_stack=1 history_size=4" "$out/race" "$seconds" && "$out/race" 5 loop && "$out/race" 5 apart
