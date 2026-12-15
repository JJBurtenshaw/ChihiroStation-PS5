#!/usr/bin/env bash
# NaomiStation - builds Flycast (the Sega Naomi / Naomi 2 / Atomiswave and Dreamcast emulator, GPL-2.0-or-later) and
# its libretro core as one static archive, packed the way tools/build-geargrafx.sh packs Geargrafx.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-flycast.sh   -> build/flycast-<target>/libflycast.a  (target: ps5, or pc with FLYCAST_COMPILER)
#
# Sources:
#   FLYCAST_SOURCE  a checkout of Flycast with the submodules its libretro core uses (default third_party/flycast):
#                   git clone https://github.com/flyinghead/flycast third_party/flycast
#                   git -C third_party/flycast submodule update --init --depth 1 core/deps/libchdr \
#                       core/deps/Vulkan-Headers core/deps/VulkanMemoryAllocator core/deps/glslang core/deps/xbyak \
#                       core/deps/rcheevos core/deps/asio core/deps/luabridge core/deps/libjuice core/deps/tinygettext
#                   git -C third_party/flycast/core/deps/tinygettext submodule update --init --depth 1
#                   Built by Flycast's own CMake (LIBRETRO=ON), Vulkan its only renderer: no OpenGL, no Lua, no
#                   crash reporter, no OpenMP, no audio backends (the frontend plays the sound).
#
# The archive is self-contained: Flycast's objects and the static libraries CMake links into its core (glslang,
# libchdr, zlib, zstd, lzma, libzip...) are linked into one relocatable object, every symbol but the libretro API is
# made local, and the API is renamed fc_retro_*. Flycast's own copies of those libraries so stay out of the app's way.
#
# FLYCAST_COMPILER: a host clang instead of the PS5's, to try the build and the packing on a PC (tools/test-flycast.sh).

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
fc=${FLYCAST_SOURCE:-$root/third_party/flycast}
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $fc/shell/libretro/libretro.cpp && -f $fc/core/hw/naomi/naomi_cart.cpp ]] || {
    echo "Flycast source missing in $fc: clone it there (see the top of this script) or set FLYCAST_SOURCE" >&2
    exit 2
}
for dep in libchdr/CMakeLists.txt glslang/CMakeLists.txt Vulkan-Headers/include VulkanMemoryAllocator/include \
    xbyak/xbyak tinygettext/external/tinycmmc; do
    [[ -e $fc/core/deps/$dep ]] || {
        echo "Flycast's submodule core/deps/${dep%%/*} is missing or incomplete: see the top of this script" >&2
        exit 2
    }
done

if [[ -n ${FLYCAST_COMPILER:-} ]]; then
    target=pc
    cc=$FLYCAST_COMPILER
    cxx=${FLYCAST_CXX_COMPILER:-${cc/clang/clang++}}
    toolchain=()
else
    # The PS5 build: the PS5 payload SDK's clang through a CMake toolchain file (tools/cmake/ps5-flycast.cmake).
    target=ps5
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    [[ -f $root/tools/cmake/ps5-flycast.cmake ]] || {
        echo "the PS5 build of Flycast needs tools/cmake/ps5-flycast.cmake (not written yet)" >&2
        exit 2
    }
    cc="$root/tooling/prospero-clang18"
    cxx="$root/tooling/prospero-clang18"
    toolchain=(-DCMAKE_TOOLCHAIN_FILE="$root/tools/cmake/ps5-flycast.cmake")
fi
out="$root/build/flycast-$target"
cmake_dir="$out/cmake"
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)
version=$(git -C "$fc" describe --tags --always 2>/dev/null || echo unknown)

# The PS5's CPU (Zen 2); on a PC, the PC's own
[[ $target == ps5 ]] && cpu="-march=znver2 -mtune=znver2" || cpu=""
options=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx"
    -DLIBRETRO=ON -DUSE_VULKAN=ON -DUSE_OPENGL=OFF -DUSE_GLES=OFF -DUSE_GLES2=OFF
    -DUSE_LUA=OFF -DUSE_BREAKPAD=OFF -DUSE_OPENMP=OFF -DUSE_DISCORD=OFF
    -DUSE_ALSA=OFF -DUSE_PULSEAUDIO=OFF -DUSE_LIBAO=OFF -DUSE_OSS=OFF
    -DUSE_HOST_GLSLANG=OFF -DUSE_HOST_LIBZIP=OFF -DUSE_HOST_LIBCHDR=OFF -DWITH_SYSTEM_ZSTD=OFF
    -DCMAKE_C_FLAGS="-DZSTD_TRACE=0 -ffunction-sections -fdata-sections $cpu"
    -DCMAKE_CXX_FLAGS="-DZSTD_TRACE=0 -ffunction-sections -fdata-sections $cpu"
    "${toolchain[@]}")

# Configured again when the options or the source's version change
stamp="$version $(printf '%s ' "${options[@]}" | sha256sum | cut -c1-16)"
if [[ ! -f $out/.stamp || $(cat "$out/.stamp") != "$stamp" || ! -f $cmake_dir/build.ninja ]]; then
    rm -rf "$out"
    mkdir -p "$cmake_dir"
    echo "==> [flycast] configuring $version for $target"
    cmake -S "$fc" -B "$cmake_dir" "${options[@]}" >"$out/configure.log" 2>&1 || {
        tail -30 "$out/configure.log" >&2
        echo "configuring Flycast failed: $out/configure.log" >&2
        exit 1
    }
    echo "$stamp" >"$out/.stamp"
fi

echo "==> [flycast] building $version ($jobs jobs)"
# Everything the core's link needs, without the link itself (the PS5 makes no shared libraries)
mapfile -t link < <(ninja -C "$cmake_dir" -t commands flycast_libretro.so | tail -1 | tr ' ' '\n')
objects=() archives=()
for word in "${link[@]}"; do
    case $word in
    *.o) objects+=("$cmake_dir/$word") ;;
    /*.a) ;; # the system's own (librt): the app links its libc
    *.a) [[ " ${archives[*]} " == *" $cmake_dir/$word "* ]] || archives+=("$cmake_dir/$word") ;;
    esac
done
(( ${#objects[@]} > 100 )) || { echo "couldn't read Flycast's objects from its link command" >&2; exit 1; }
ninja -C "$cmake_dir" -j "$jobs" "${objects[@]#"$cmake_dir/"}" "${archives[@]#"$cmake_dir/"}" >"$out/build.log" 2>&1 || {
    grep -E 'error|Error' "$out/build.log" | head -30 >&2
    echo "compiling Flycast failed: $out/build.log" >&2
    exit 1
}

echo "==> [flycast] isolating its symbols (${#objects[@]} objects, ${#archives[@]} libraries)"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/flycast.o" "${objects[@]}" --start-group "${archives[@]}" --end-group
# The libretro API only: Flycast's other retro_* (retro_get_system_directory...) and libretro-common's are its own
api_names='set_environment|set_video_refresh|set_audio_sample|set_audio_sample_batch|set_input_poll|set_input_state'
api_names+='|init|deinit|api_version|get_system_info|get_system_av_info|set_controller_port_device|reset|run'
api_names+='|serialize_size|serialize|unserialize|cheat_reset|cheat_set|load_game|load_game_special|unload_game'
api_names+='|get_region|get_memory_data|get_memory_size'
"$nm" --defined-only --extern-only "$work/flycast.o" | awk '{print $NF}' | grep -E "^retro_($api_names)\$" |
    sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in Flycast's libretro core" >&2; exit 1; }
sed 's/.*/& fc_&/' "$work/api.txt" >"$work/rename.txt"
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/flycast.o" "$work/flycast-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/flycast-local.o" "$work/flycast-$target.o"
rm -f "$out/libflycast.a"
"$ar" rcs "$out/libflycast.a" "$work/flycast-$target.o"
# What the archive still needs from the app (libc, libm, libstdc++, Vulkan's loader...): listed for the PS5's link
"$nm" --undefined-only "$work/flycast-$target.o" | awk '{print $NF}' | sort -u >"$out/imports.txt"
echo "==> [flycast] $(wc -l <"$work/api.txt") libretro functions as fc_retro_*, $(wc -l <"$out/imports.txt") imports"
echo "==> [flycast] $out/libflycast.a"
