#!/bin/bash
# Builds and runs the engine with a sanitizer on Linux. Usage: tests/race/build.sh JUCE_FOLDER OUTPUT_FOLDER [thread|undefined|address|calm|none] [SECONDS]
# "calm" is no sanitizer: it counts what the thread of the sound card asks of the system while it is in the callback (calm.cpp), and fails when Yosegi asks for anything at all.
# Needs g++ or clang++ and nothing else, because the engine uses only the parts of JUCE that need no window.
# JOBS limits how many files are built at once, where there is little memory.
set -e
out="$2"; kind="${3:-thread}"; seconds="${4:-15}"; cxx="${CXX:-g++}"; mkdir -p "$out"
# Through links, so that a space in either folder does no harm.
ln -sfn "$(cd "$(dirname "$0")/../.." && pwd)" "$out/yosegi"; ln -sfn "$1/modules" "$out/juce"; mkdir -p "$out/app"; for f in Audio.h Audio.cpp Jobs.h; do ln -sf "../yosegi/src/app/$f" "$out/app/$f"; done; ln -sf ../yosegi/tests/race/Plugins.h "$out/app/Plugins.h"; here="$out/yosegi"; juce="$out/juce"
checks="-fsanitize=$kind"; [ "$kind" = none ] && checks=""; [ "$kind" = calm ] && checks="-DYOSEGI_CALM=1 -rdynamic"
flags="-std=c++20 -O1 -g $checks -fno-omit-frame-pointer -w -I$juce -I$out/app -I$here/src -DYOSEGI_ENGINE_ONLY=1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -DNDEBUG=1 -DJUCE_USE_FLAC=0 -DJUCE_USE_OGGVORBIS=0 -DJUCE_USE_OPUS=0 -DJUCE_ALSA=0 -DJUCE_JACK=0 -DJUCE_MODAL_LOOPS_PERMITTED=1"
[ "$kind" = undefined ] && flags="$flags -fno-sanitize-recover=undefined"
files="$juce/juce_core/juce_core.cpp $juce/juce_core/juce_core_CompilationTime.cpp $juce/juce_core/juce_core_zlib.c $juce/juce_audio_basics/juce_audio_basics.cpp $juce/juce_audio_formats/juce_audio_formats.cpp $juce/juce_events/juce_events.cpp $juce/juce_audio_devices/juce_audio_devices.cpp"
for f in Engine SongTime Fx Player Pcm Automation Edit Tempo Midi Model Room Repair Pitch Amp Synth Loudness Filters; do files="$files $here/src/core/$f.cpp"; done
for f in $files "$here/tests/race/race.cpp" "$here/tests/race/rest.cpp" "$here/tests/race/sound.cpp" "$here/tests/race/calm.cpp" "$out/app/Audio.cpp"; do echo "$( [ "${f%.c}" = "$f" ] && echo "$cxx $flags" || echo "${CC:-gcc} ${flags/-std=c++20/}") -c '$f' -o '$out/$(basename "${f%.*}").o'"; done | xargs -P "${JOBS:-$(nproc)}" -d '\n' -n 1 bash -c
parts="$(ls "$out"/*.o | grep -v '/race.o$\|/sound.o$')"; for f in race sound; do $cxx $checks "$out/$f.o" $parts -o "$out/$f" -lpthread -ldl -lrt; done
export TSAN_OPTIONS="halt_on_error=0 second_deadlock_stack=1 history_size=4"
"$out/race" "$seconds" && "$out/race" 5 loop && "$out/race" 5 apart && "$out/sound" "$seconds"
