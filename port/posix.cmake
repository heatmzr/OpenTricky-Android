# ============================================================================
# SSX Tricky -- Linux and Nintendo Switch builds (included by CMakeLists.txt)
#
#   Switch (devkitPro, devkitA64 + libnx + switch-sdl2 + switch-mesa):
#     aarch64-none-elf-cmake -S port -B port/build-switch -DCMAKE_BUILD_TYPE=Release
#     cmake --build port/build-switch -j      -> "SSX Tricky.nro"
#   Linux (SDL2, OpenGL):
#     cmake -S port -B port/build-linux -DCMAKE_BUILD_TYPE=Release
#
# The Win32 calls the game's host code makes come from xboxrecomp's platform
# layer plus port/src/posix/ (headers named after the Windows ones, so the
# shared sources keep their includes). See OpenTrickyNX's docs/switch.md.
# ============================================================================

# No a*b+c as one fused multiply-add, as on Windows (CMakeLists.txt, which
# returns before its own line for these builds): it rounds once instead of
# twice, and the copies in one local race must all calculate the same.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options($<$<COMPILE_LANGUAGE:C>:-ffp-contract=off>)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(SSX_PS2_BUTTONS "Build the PS2 original button style" ON)
if(SSX_PS2_BUTTONS)
    add_compile_definitions(SSX_PS2_BUTTONS_READY=1)
endif()

# A build check without the game: every function the translated code would
# provide becomes a stub that stops the program (tools/stub_gen.py).
# The result builds and links but does not play; CI uses it.
option(SSX_STUB_GEN "Link without the translated game (build check only)" OFF)

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# Android (Meta Quest, docs/quest/): SDL2 built from source here, as the
# shared library SDLActivity loads; OpenXR's loader from Khronos' Android
# package (port/quest/build_quest.sh fetches both).
if(ANDROID)
    set(OT_SDL2_SOURCE "" CACHE PATH "SDL2 source tree (2.30 or later)")
    set(OT_OPENXR_SDK "" CACHE PATH "openxr_loader_for_android, unpacked (prefab/ and jni/)")
    if(NOT EXISTS "${OT_SDL2_SOURCE}/CMakeLists.txt")
        message(FATAL_ERROR "Android: set OT_SDL2_SOURCE to an SDL2 source tree")
    endif()
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    # OT_PHONE (port/android/, docs/android/): a plain Android phone build --
    # no OpenXR, touch controls, SDL's HIDAPI drivers for the DualSense.
    # OFF (the Quest build): everything below exactly as before.
    option(OT_PHONE "Android phone build (no OpenXR, touch controls)" OFF)
    if(OT_PHONE)
        # The DualSense's rumble, light bar and player lights over USB.
        set(SDL_HIDAPI ON CACHE BOOL "" FORCE)
    else()
    # SDL's HIDAPI drivers are C++; Android's own game-controller API
    # still gives Bluetooth pads without them.
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    endif()
    add_subdirectory("${OT_SDL2_SOURCE}" "${CMAKE_BINARY_DIR}/SDL2")
    if(OT_PHONE)
        # hid.cpp needs the C++ runtime: the NDK's static one, linked into
        # libSDL2.so (SDL links with the C driver, which leaves it out)
        target_link_libraries(SDL2 PRIVATE c++_static c++abi)
    endif()
    if(NOT OT_PHONE)
    add_library(ot_openxr_loader SHARED IMPORTED GLOBAL)
    set_target_properties(ot_openxr_loader PROPERTIES
        IMPORTED_LOCATION "${OT_OPENXR_SDK}/prefab/modules/openxr_loader/libs/android.${ANDROID_ABI}/libopenxr_loader.so"
        INTERFACE_INCLUDE_DIRECTORIES "${OT_OPENXR_SDK}/prefab/modules/headers/include")
    endif()
    # The generated code and the runtime were written for GCC: clang's
    # stricter defaults are warnings here, as GCC has them.
    add_compile_options(-Wno-incompatible-function-pointer-types -Wno-int-conversion
                        -Wno-incompatible-pointer-types -Wno-implicit-int
                        -Wno-return-type -Wno-unused-command-line-argument
                        # bionic's fortified memcpy & co are overloadable and
                        # refuse the translated code's integer addresses
                        -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0)
endif()

# The game's x86 registers in CPU registers instead of thread-local memory
# (xboxrecomp/src/kernel/xbox_guest_regs.h). Every C file of the program,
# xboxrecomp's included, gets the header first, so none of them uses those
# registers for anything else. OFF: the thread-local registers, as elsewhere.
if(NINTENDO_SWITCH)
    option(OT_GUEST_REGS "Keep the game's x86 registers in CPU registers" ON)
    if(OT_GUEST_REGS)
        add_compile_definitions(XBOX_GUEST_REGS=1)
        add_compile_options("$<$<COMPILE_LANGUAGE:C>:-include${XBOXRECOMP_DIR}/src/kernel/xbox_guest_regs.h>")
    endif()
    # Guest stack accesses skip the address check (the stack is always guest
    # RAM; port/src/recomp/recomp_types.h, XBOX_STACK_UNCHECKED).
    option(OT_FAST_MEMCHECK "No address check on guest stack accesses" ON)
    if(OT_FAST_MEMCHECK)
        add_compile_definitions(XBOX_STACK_UNCHECKED=1)
    endif()
    # Null-pointer accesses absorbed by guest page 0 rather than a page of
    # their own: one compare less per access, but a sky effect flashes white
    # (XBOX_NULL_IN_PAGE0). Off; only to measure.
    option(OT_NULL_IN_PAGE0 "Null-pointer accesses land on guest page 0" OFF)
    if(OT_NULL_IN_PAGE0)
        add_compile_definitions(XBOX_NULL_IN_PAGE0=1)
    endif()
endif()
if(ANDROID)
    # Guest stack accesses keep the address check (OFF): the translator tags
    # some esp-relative accesses that are not stack ones -- sub_00012F60 walks
    # a table through esp + (table - stack), with the table in the 0x80000000
    # RAM alias, which only the check folds: on the Quest that crashed every
    # race load (Garibaldi). ON skips it, as on the Switch. The guest
    # registers stay thread-local: clang has no global register variables
    # (OT_GUEST_REGS is GCC-only).
    option(OT_FAST_MEMCHECK "No address check on guest stack accesses" OFF)
    if(OT_FAST_MEMCHECK)
        add_compile_definitions(XBOX_STACK_UNCHECKED=1)
    endif()
endif()
# GCC 16 may join a volatile load or store with the instruction next to it.
# The fault handler (xboxrecomp/src/platform/host_fault.c) steps over single
# accesses to the trapped hardware registers and knows only some of the joined
# forms: keep them apart. C only (no C++ file here reads game memory).
# Compilers without the option skip it. Not for the Switch: not measured there.
if(NOT NINTENDO_SWITCH)
    include(CheckCCompilerFlag)
    check_c_compiler_flag(-fno-fuse-ops-with-volatile-access OT_HAVE_NO_FUSE_VOLATILE)
    if(OT_HAVE_NO_FUSE_VOLATILE)
        add_compile_options("$<$<COMPILE_LANGUAGE:C>:-fno-fuse-ops-with-volatile-access>")
    endif()
endif()
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")
if(NOT RECOMP_GEN_SOURCES AND NOT SSX_STUB_GEN)
    message(FATAL_ERROR
        "port/src/recomp/gen/ is empty: the translated game code has not been "
        "generated yet. It is made from your own copy of the game and is never "
        "stored in this repository -- see docs/building.md.")
endif()

set(GAME_SOURCES
    src/main.c
    src/launcher.c
    src/settings.c
    src/controls.c
    src/hostui.c
    src/recomp_manual.c
    src/rider_solid.c
    src/xmashats.c
    src/pass_tags.c
    src/fps_cap.c
    src/aspect.c
    src/vr_stereo.c
    src/alttracks.c
    src/riderfiles.c
    src/customlook.c
    src/extras.c
    src/drawdist.c
    src/distfog.c
    src/farland.c
    src/patchslots.c
    src/terrain_seams.c
    src/pumplag.c
    src/strmwalk.c
    src/chantfix.c
    src/ctlscheme.c
    src/ps2legend.c
    src/fullfade.c
    src/drawpool.c
    src/knockdown.c
    src/hud_anchor.c
    src/perf_hooks.c
    src/netplay/np_net.c
    src/netplay/np_menu.c
    src/frame_clock.c
    src/riderlod.c
    src/riderarena.c
    src/tvthin.c       # TV-only race-tick savings, off unless OT_TV_CRT / OT_TV_THIN
    src/shadowvb.c
    src/weather.c
    src/extras_off.c
    src/xapi_input_hle.c
    src/recomp/recomp_probe.c
    src/recomp/recomp_sse_approx.c
    src/recomp/recomp_sse_ftz.c
    src/posix/ot_posix.c
    src/posix/ot_pad.c
    src/posix/ot_crash.c
)
if(ANDROID AND OT_PHONE)
    # the files folder, log and env.txt as on the Quest (ot_android.c), and
    # the phone's own: touch controls, controllers, haptics (src/android/);
    # ot_tablet.c: the touch layouts' defaults on a tablet (docs/android/TABLET.md)
    list(APPEND GAME_SOURCES src/quest/ot_android.c src/android/ot_phone.c src/android/ot_touch.c
                             src/android/ot_touch_draw.c src/android/ot_tablet.c src/android/ot_tapmenu.c
                             src/android/ot_audio_mix.c src/android/ot_padrumble.c
                             src/android/ot_guide.c src/ot_guide_pages.c)
elseif(ANDROID)
    list(APPEND GAME_SOURCES src/quest/ot_android.c src/quest/ot_xr.c src/quest/ot_vr_input.c src/quest/ot_pad_source.c src/quest/ot_dome_warp.c src/quest/ot_vr_aim.c src/quest/ot_vr_point.c src/quest/ot_vr_pads.c src/quest/ot_vr_pads_art.c src/android/ot_tapmenu.c src/quest/ot_sdl_hid_off.c src/ot_guide_pages.c)
endif()

# ── Resources ──────────────────────────────────────────────────────────────
# What the Windows build links into the executable as RCDATA (ssx_recomp.rc.in)
# is copied to res/<NAME>: in the Switch romfs, or beside the Linux binary.
# FindResourceA (xboxrecomp's win32_compat.c) reads them back from there.
set(SSX_RES_DIR "${CMAKE_BINARY_DIR}/romfs/res")
set(SSX_BTNICONS "${CMAKE_CURRENT_SOURCE_DIR}/assets/btnicons/juliocacko")
set(SSX_BTNICONS_DRAWN "${CMAKE_CURRENT_SOURCE_DIR}/assets/btnicons/drawn")
set(SSX_BTNICONS_PADS "${CMAKE_CURRENT_SOURCE_DIR}/assets/btnicons/pads")
set(SSX_HDTEX_INDEX "${CMAKE_CURRENT_SOURCE_DIR}/assets/hdtex_index.txt")
file(GLOB SSX_BTNICONS_PS2 "${CMAKE_CURRENT_SOURCE_DIR}/assets/btnicons/ps2/ps2_*.png")
set(SSX_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(SSX_APP_ICON "") # unused here
set(SSX_MANIFEST "")
set(SSX_BTNICONS_PS2_RC "")
if(SSX_PS2_BUTTONS)
    foreach(f IN LISTS SSX_BTNICONS_PS2)
        get_filename_component(n "${f}" NAME_WE)
        string(TOUPPER "${n}" n)
        string(APPEND SSX_BTNICONS_PS2_RC "${n} RCDATA \"${f}\"\n")
    endforeach()
endif()
configure_file(src/ssx_recomp.rc.in "${CMAKE_BINARY_DIR}/ssx_recomp_posix.rc" @ONLY)
file(STRINGS "${CMAKE_BINARY_DIR}/ssx_recomp_posix.rc" _rc_lines REGEX "^[A-Z0-9_]+ +RCDATA +\"")
file(MAKE_DIRECTORY "${SSX_RES_DIR}")
set(SSX_RES_FILES "")
foreach(line IN LISTS _rc_lines)
    string(REGEX REPLACE "^([A-Z0-9_]+) +RCDATA +\"([^\"]+)\".*" "\\1;\\2" _pair "${line}")
    list(GET _pair 0 _name)
    list(GET _pair 1 _src)
    add_custom_command(OUTPUT "${SSX_RES_DIR}/${_name}"
        COMMAND ${CMAKE_COMMAND} -E copy "${_src}" "${SSX_RES_DIR}/${_name}"
        DEPENDS "${_src}" VERBATIM)
    list(APPEND SSX_RES_FILES "${SSX_RES_DIR}/${_name}")
endforeach()
add_custom_target(ssx_resources DEPENDS ${SSX_RES_FILES})

# ── Translated game code, or the build-check stubs ─────────────────────────
add_library(ssx_host OBJECT ${GAME_SOURCES})
# The usage requirements (include paths) of the runtime.
target_link_libraries(ssx_host PRIVATE xboxrecomp)
# Screenshots (src/hostui.c, 0.1.4): miniz's PNG writer, as on Windows.
# The designs (nv2a_designs.c) write their PNGs with it too.
# The TV build stores its large audio files packed (losslessly, by
# tools/otpack.py), and the kernel's file reads unpack them as the game reads
# (src/ot_pack.c, src/ot_pack_fd.c; xboxrecomp kernel_file.c under
# OT_PACKED_FILES). That needs miniz's inflate too. Off in every other build.
option(OT_PACKED_FILES "Read files packed by tools/otpack.py (the TV build)" OFF)
set(OT_MINIZ_DEFS MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
if(NOT OT_PACKED_FILES)
    list(APPEND OT_MINIZ_DEFS MINIZ_NO_INFLATE_APIS)
endif()
add_library(ssx_miniz STATIC third_party/miniz/miniz.c)
target_include_directories(ssx_miniz PUBLIC third_party/miniz)
target_compile_definitions(ssx_miniz PUBLIC ${OT_MINIZ_DEFS})
target_link_libraries(ssx_host PRIVATE ssx_miniz)
# nv2a_designs.c calls it from inside xbox_nv2a: said here so that GNU ld, which
# reads static libraries in order, gets miniz after it.
target_link_libraries(xbox_nv2a PRIVATE ssx_miniz)
if(OT_PACKED_FILES)
    add_library(ot_pack STATIC src/ot_pack.c src/ot_pack_fd.c src/ot_lzma.c)
    target_include_directories(ot_pack PUBLIC src)
    target_link_libraries(ot_pack PUBLIC ssx_miniz)
    target_compile_definitions(xbox_kernel PRIVATE OT_PACKED_FILES=1)
    target_compile_definitions(ssx_host PRIVATE OT_PACKED_FILES=1)   # main.c: the phone's packed-folder check
    target_link_libraries(xbox_kernel PRIVATE ot_pack)
endif()
# Some host sources only include <windows.h> under _WIN32 and still use its
# types; giving every one the compat header keeps them unchanged.
target_compile_options(ssx_host PRIVATE -include "${CMAKE_CURRENT_SOURCE_DIR}/src/posix/compat/windows.h"
                                        -Werror=implicit-function-declaration)
# WCHAR is wchar_t in host code, as on Windows (xbox_winnt.h).
target_compile_definitions(ssx_host PRIVATE XBOX_HOST_WCHAR=1)
set(SSX_STUB_SOURCES "")
if(SSX_STUB_GEN AND NOT RECOMP_GEN_SOURCES)
    set(SSX_STUB_C "${CMAKE_BINARY_DIR}/stub_gen/stubs.c")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # Stubs for every symbol the host code and runtime expect from the
    # translated game: whatever is still undefined after a trial link.
    add_custom_command(OUTPUT "${SSX_STUB_C}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/stub_gen.py"
                --nm "${CMAKE_NM}" --out "${SSX_STUB_C}"
                $<TARGET_OBJECTS:ssx_host>
                $<TARGET_FILE:xbox_kernel> $<TARGET_FILE:xbox_d3d8> $<TARGET_FILE:xbox_dsound>
                $<TARGET_FILE:xbox_input> $<TARGET_FILE:xbox_apu> $<TARGET_FILE:xbox_nv2a>
                $<TARGET_FILE:platform>
        DEPENDS ssx_host xbox_kernel xbox_d3d8 xbox_dsound xbox_input xbox_apu xbox_nv2a platform
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/stub_gen.py"
        COMMAND_EXPAND_LISTS
        COMMENT "Stubs for the translated game (build check)")
    set(SSX_STUB_SOURCES "${SSX_STUB_C}")
endif()

if(ANDROID)
    # libmain.so: SDLActivity loads it and calls SDL_main (src/main.c)
    add_library(${PROJECT_NAME} SHARED
        $<TARGET_OBJECTS:ssx_host>
        ${RECOMP_GEN_SOURCES}
        ${SSX_STUB_SOURCES}
    )
else()
add_executable(${PROJECT_NAME}
    $<TARGET_OBJECTS:ssx_host>
    ${RECOMP_GEN_SOURCES}
    ${SSX_STUB_SOURCES}
)
endif()
add_dependencies(${PROJECT_NAME} ssx_resources)
if(ANDROID)
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "main")
else()
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "ssx_tricky")
endif()

foreach(t ssx_host ${PROJECT_NAME})
    target_include_directories(${t} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/posix/compat
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
        ${XBOXRECOMP_DIR}/include
        ${XBOXRECOMP_DIR}/src
    )
    # The generated code and the host sources were written for GCC on
    # Windows; these keep its warnings from stopping the build.
    target_compile_options(${t} PRIVATE -Wno-int-conversion -Wno-incompatible-pointer-types
                                        -fno-strict-aliasing -fwrapv)
endforeach()

option(OT_RELEASE "Release build (version without -dev)" OFF)
if(OT_RELEASE)
    target_compile_definitions(ssx_host PRIVATE OT_RELEASE=1)
endif()

if(NOT TARGET SDL2::SDL2)
    find_package(SDL2 REQUIRED)
endif()
# Seen by xboxrecomp too: the Vulkan build on the Switch swaps the Mesa that
# devkitPro's SDL2 links for mesa-switch's (xboxrecomp/src/d3d/CMakeLists.txt).
if(NINTENDO_SWITCH AND TARGET SDL2::SDL2-static)
    set_target_properties(SDL2::SDL2-static PROPERTIES IMPORTED_GLOBAL TRUE)
endif()
target_include_directories(ssx_host PRIVATE ${SDL2_INCLUDE_DIRS})
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp ssx_miniz SDL2::SDL2 m)
if(ANDROID AND OT_PHONE)
    target_compile_definitions(ssx_host PRIVATE OT_PHONE=1)
    target_link_libraries(${PROJECT_NAME} PRIVATE GLESv3 EGL android log)
    # The touch overlay goes over the finished picture just before it is
    # shown; the touch buttons join player 1's pad as the Quest's Touch
    # controllers do; controller rumble the Android driver lacks goes to
    # Android's own vibrators (src/android/ot_phone.c). The shared renderer,
    # controls.c and ot_pad.c stay as they are.
    target_link_options(${PROJECT_NAME} PRIVATE
        "LINKER:--wrap=SDL_GL_SwapWindow" "LINKER:--wrap=SDL_GameControllerRumble"
        "LINKER:--wrap=XInputGetState" "LINKER:--wrap=XInputSetState"
        # for the Android Emulator only (OT_PHONE_GLES_MINOR, ot_phone.c)
        "LINKER:--wrap=SDL_GL_SetAttribute" "LINKER:--wrap=glShaderSource"
        # no ES 3.2 context: retry 3.1 (the emulator; ot_phone.c)
        "LINKER:--wrap=SDL_GL_CreateContext")
elseif(ANDROID)
    target_compile_definitions(ssx_host PRIVATE OT_XR=1)
    target_link_libraries(ssx_host PRIVATE ot_openxr_loader)
    target_link_libraries(${PROJECT_NAME} PRIVATE ot_openxr_loader GLESv3 EGL android log)
    # the OpenXR hook in the renderer (xboxrecomp/src/d3d/d3d8_gl_device.c)
    target_compile_definitions(xbox_d3d8 PRIVATE OT_XR=1)
endif()

if(NINTENDO_SWITCH)
    # Title, author and version on the Homebrew Menu.
    file(STRINGS "${SSX_SRC_DIR}/version.h" _v REGEX "#define OT_VERSION_(MAJOR|MINOR|PATCH) ")
    string(REGEX REPLACE ".*MAJOR +([0-9]+).*MINOR +([0-9]+).*PATCH +([0-9]+).*" "\\1.\\2.\\3" OT_VERSION "${_v}")
    if(NOT OT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        set(OT_VERSION "0.0.0")
    endif()
    nx_generate_nacp(ssx_tricky.nacp
        NAME "SSX Tricky (OpenTricky)"
        AUTHOR "OpenTricky contributors"
        VERSION "${OT_VERSION}")
    set(_nro_icon "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/switch/icon.jpg")
        set(_nro_icon ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/switch/icon.jpg")
    endif()
    nx_create_nro(${PROJECT_NAME}
        OUTPUT "${CMAKE_BINARY_DIR}/SSX Tricky.nro"
        NACP ssx_tricky.nacp
        ROMFS "${CMAKE_BINARY_DIR}/romfs"
        ${_nro_icon})
    # Function names for XBOX_PROFILE's report (xbox_profile.c), read from
    # next to the .nro: addresses, sizes and names only.
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND sh -c "\"$0\" -n -S --defined-only \"$1\" | grep ' [TtWw] ' > \"$2\""
                "${CMAKE_NM}" "$<TARGET_FILE:${PROJECT_NAME}>" "${CMAKE_BINARY_DIR}/SSX Tricky.sym"
        VERBATIM)
endif()
