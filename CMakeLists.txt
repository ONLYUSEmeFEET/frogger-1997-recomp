cmake_minimum_required(VERSION 3.20)
project(frogger1997 C CXX RC)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)

set(THIRD_PARTY_DIR "${CMAKE_SOURCE_DIR}/third_party")
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(SDL2_ROOT       "${THIRD_PARTY_DIR}/SDL2" CACHE PATH "SDL2 VC prefix")
    set(SDL2_INCLUDE    "${SDL2_ROOT}/include")
    set(SDL2_LIB        "${SDL2_ROOT}/lib/x86/SDL2.lib")
    set(SDL2_DLL        "${SDL2_ROOT}/lib/x86/SDL2.dll")
    set(OPENAL_ROOT     "${THIRD_PARTY_DIR}/openal-soft" CACHE PATH "OpenAL Soft root")
    set(OPENAL_LIB      "${OPENAL_ROOT}/libs/Win32/OpenAL32.lib" CACHE FILEPATH "OpenAL import library")
    set(OPENAL_DLL      "${OPENAL_ROOT}/bin/Win32/soft_oal.dll" CACHE FILEPATH "OpenAL runtime DLL")
else()
    set(SDL2_ROOT       "${THIRD_PARTY_DIR}/SDL2/i686-w64-mingw32" CACHE PATH "SDL2 MinGW32 prefix")
    set(SDL2_INCLUDE    "${SDL2_ROOT}/include")
    set(SDL2_LIB        "${SDL2_ROOT}/lib/libSDL2.dll.a")
    set(SDL2_DLL        "${SDL2_ROOT}/bin/SDL2.dll")
    set(OPENAL_ROOT     "${THIRD_PARTY_DIR}/openal-soft" CACHE PATH "OpenAL Soft root")
    set(OPENAL_LIB      "${OPENAL_ROOT}/libs/Win32/libOpenAL32.dll.a" CACHE FILEPATH "OpenAL import library")
    set(OPENAL_DLL      "${OPENAL_ROOT}/bin/Win32/soft_oal.dll" CACHE FILEPATH "OpenAL runtime DLL")
endif()
set(PSYCROSS_ROOT   "${THIRD_PARTY_DIR}/psycross")

# --- 1. PsyCross static library ---
file(GLOB_RECURSE PSYCROSS_SRCS_C
    "${PSYCROSS_ROOT}/src/*.c"
    "${PSYCROSS_ROOT}/src/*.C"
)
file(GLOB_RECURSE PSYCROSS_SRCS_CPP
    "${PSYCROSS_ROOT}/src/*.cpp"
)

set_source_files_properties(${PSYCROSS_SRCS_C} PROPERTIES LANGUAGE C)
set_source_files_properties(${PSYCROSS_SRCS_CPP} PROPERTIES LANGUAGE CXX)

add_library(psycross STATIC ${PSYCROSS_SRCS_C} ${PSYCROSS_SRCS_CPP})

target_include_directories(psycross PUBLIC
    "${PSYCROSS_ROOT}/include"
    "${PSYCROSS_ROOT}/include/psx"
    "${SDL2_INCLUDE}"
    "${SDL2_INCLUDE}/SDL2"
    "${OPENAL_ROOT}/include"
)

target_compile_definitions(psycross PUBLIC
    USE_EXTENDED_PRIM_POINTERS=1
    USE_PGXP=1
    SDL_MAIN_HANDLED=1
)

if(MSVC)
    target_compile_definitions(psycross PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_compile_options(psycross PRIVATE
        /O2 /DNDEBUG
        -Wno-write-strings -Wno-narrowing -Wno-unused-result -Wno-microsoft-include
        -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-implicit-function-declaration
    )
else()
    target_compile_options(psycross PRIVATE
        $<$<COMPILE_LANGUAGE:C>:-std=gnu11 -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-implicit-function-declaration -Wno-unused-result>
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-write-strings -Wno-narrowing -Wno-unused-result>
    )
endif()

target_link_libraries(psycross PUBLIC
    "${SDL2_LIB}"
    "${OPENAL_LIB}"
    opengl32
    winmm
    gdi32
    imm32
    ole32
    oleaut32
    version
    uuid
    setupapi
)

# --- 2. Millennium Rendering API (src/api/) ---
set(FROGGER_API_SRCS
    src/api/MR_ANIM.C
    src/api/MR_ANIM2.C
    src/api/mr_anim3.C
    src/api/MR_COLL.C
    src/api/MR_C_PAK.C
    src/api/MR_DEBUG.C
    src/api/MR_DISP.C
    src/api/MR_FILE.C
    src/api/MR_FONT.C
    src/api/MR_FRAME.C
    src/api/MR_FX.C
    src/api/MR_INPUT.C
    src/api/MR_LIGHT.C
    src/api/MR_MATH.C
    src/api/MR_MEM.C
    src/api/MR_MESH.C
    src/api/MR_MISC.C
    src/api/MR_MOF.C
    src/api/MR_OBJ.C
    src/api/MR_OT.C
    src/api/MR_OVER.C
    src/api/MR_PART.C
    src/api/MR_PRES.C
    src/api/MR_QUAT.C
    src/api/MR_SOUND.C
    src/api/MR_SPLIN.C
    src/api/MR_SPRT.C
    src/api/mr_stat.c
    src/api/MR_VIEW.C
    src/api/MR_VRAM.C
    src/api/MR_P_F3.C
    src/api/MR_P_F4.C
    src/api/MR_P_G3.C
    src/api/MR_P_G4.C
    src/api/MR_P_FT3.C
    src/api/MR_P_FT4.C
    src/api/MR_P_GT3.C
    src/api/MR_P_GT4.C
    src/api/MR_P_E3.C
    src/api/MR_P_E4.C
    src/api/MR_P_GE3.C
    src/api/MR_P_GE4.C
    src/api/MR_PHLF3.C
    src/api/MR_PHLF4.C
    src/api/MR_S_F3.C
    src/api/MR_S_F4.C
    src/api/MR_S_FT3.C
    src/api/MR_S_FT4.C
    src/api/MR_S_G3.C
    src/api/MR_S_G4.C
    src/api/MR_S_GT3.C
    src/api/MR_S_GT4.C
    src/api/MR_S_E3.C
    src/api/MR_S_E4.C
    src/api/MR_S_GE3.C
    src/api/MR_S_GE4.C
)

# --- 3. Frogger Game Logic (src/game/) ---
set(FROGGER_GAME_SRCS
    src/game/MAIN.C
    src/game/PROJECT.C
    src/game/SPRDATA.C
    src/game/GAMEFONT.C
    src/game/mapload.C
    src/game/mapdisp.c
    src/game/gamesys.C
    src/game/LIBRARY.C
    src/game/PARTICLE.C
    src/game/MAPVIEW.C
    src/game/CAMERA.C
    src/game/ENTITY.C
    src/game/form.C
    src/game/OPTIONS.C
    src/game/FROG.C
    src/game/GRID.C
    src/game/PATH.C
    src/game/ZONE.C
    src/game/COLLIDE.C
    src/game/MISC.C
    src/game/mapdebug.c
    src/game/ENTLIB.C
    src/game/froguser.C
    src/game/scripts.c
    src/game/sound.c
    src/game/stream.c
    src/game/MEMCARD.C
    src/game/ent_des.c
    src/game/ent_vol.c
    src/game/ent_swp.c
    src/game/ent_sub.c
    src/game/ent_sky.c
    src/game/ent_org.c
    src/game/ent_jun.c
    src/game/ent_gen.c
    src/game/ent_for.c
    src/game/ent_arn.c
    src/game/ent_cav.c
    src/game/formlib.C
    src/game/HUD.C
    src/game/score.C
    src/game/scripter.c
    src/game/LoadSave.c
    src/game/PLAYXA.C
    src/game/tempopt.c
    src/game/EFFECTS.C
    src/game/xalist.c
    src/game/SELECT.C
    src/game/model.C
    src/game/HSView.c
    src/game/froganim.c
    src/game/hsinput.c
    src/game/credits.c
    src/game/WATER.C
    src/game/pause.c
)

# --- 4. Windows 11 Native Bridges (src/win32/) ---
set(FROGGER_WIN32_SRCS
    src/win32/win32_main.c
    src/win32/win32_config.c
    src/win32/win32_crash.c
    src/win32/fastram_compat.c
    src/win32/embedded_binaries.c
    src/win32/libsnd_shim.c
    src/win32/audio_xa_wav.c
    src/win32/fmv_str.c
    src/win32/vfs_mods.c
    src/win32/psyq_compat.c
    src/win32/input_remap.c
    src/win32/ui_overlay.c
    src/win32/arcade_mode.c
    src/win32/controls_ui.c
    src/win32/menu_pages.c
    src/win32/net_tcp.c
    src/win32/net_lobby_ui.c
    src/win32/png_load.c
    src/win32/gfx_fx.c
    src/win32/frog_customizer.c
    src/win32/frog_customizer_gl.c
    src/win32/museum_ui.c
    src/win32/museum_gl.c
)

set_source_files_properties(${FROGGER_API_SRCS} ${FROGGER_GAME_SRCS} ${FROGGER_WIN32_SRCS} PROPERTIES LANGUAGE C)

add_executable(frogger
    ${FROGGER_API_SRCS}
    ${FROGGER_GAME_SRCS}
    ${FROGGER_WIN32_SRCS}
    src/win32/frogger.rc
)

target_include_directories(frogger PRIVATE
    "${CMAKE_SOURCE_DIR}/src/win32"
    "${CMAKE_SOURCE_DIR}/src/game"
    "${CMAKE_SOURCE_DIR}/src/api"
)

target_compile_definitions(frogger PRIVATE
    __psx=1
    FROGGER_WIN32_PORT=1
)

if(MSVC)
    target_compile_definitions(frogger PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(frogger PRIVATE
        /O2 /DNDEBUG
        -Wno-incompatible-pointer-types
        -Wno-int-conversion
        -Wno-implicit-function-declaration
        -Wno-return-mismatch
        -Wno-pointer-sign
        -Wno-unused-variable
        -Wno-unused-but-set-variable
        -Wno-unused-function
        -Wno-parentheses
        -Wno-switch
        -Wno-comment
        -Wno-char-subscripts
        -Wno-deprecated-non-prototype
        -Wno-old-style-definition
        -Wno-microsoft-include
        -Wno-nonportable-include-path
        -fno-strict-aliasing
        -Xclang -fcommon
    )
    target_link_libraries(frogger PRIVATE psycross ws2_32 comdlg32 user32 shell32 advapi32)
    target_link_options(frogger PRIVATE /DYNAMICBASE /NXCOMPAT /SAFESEH:NO /MANIFEST:NO /SUBSYSTEM:CONSOLE,6.0)
else()
    target_compile_options(frogger PRIVATE
        $<$<COMPILE_LANGUAGE:C>:
            -std=gnu11
            -fcommon
            -fno-strict-aliasing
            -Wno-incompatible-pointer-types
            -Wno-int-conversion
            -Wno-implicit-function-declaration
            -Wno-return-mismatch
            -Wno-pointer-sign
            -Wno-unused-variable
            -Wno-unused-but-set-variable
            -Wno-unused-function
            -Wno-parentheses
            -Wno-switch
            -Wno-comment
            -Wno-char-subscripts
            -Wno-deprecated-non-prototype
            -Wno-old-style-definition
        >
    )
    target_link_libraries(frogger PRIVATE psycross ws2_32 comdlg32 m)
    target_link_options(frogger PRIVATE -static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic -Wl,--dynamicbase -Wl,--nxcompat -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,0 $<$<CONFIG:Release>:-s>)
endif()

# Copy runtime DLLs & RecompLauncher manifest next to frogger.exe automatically
add_custom_command(TARGET frogger POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SDL2_DLL}"
        "$<TARGET_FILE_DIR:frogger>/SDL2.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${OPENAL_DLL}"
        "$<TARGET_FILE_DIR:frogger>/OpenAL32.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/recomplauncher.json"
        "$<TARGET_FILE_DIR:frogger>/recomplauncher.json"
)
