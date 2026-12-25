# lfsp.asi, the LFSP plugin (windows and roof, lights, traffic, racer list). dx11z finds it by module name.
add_library( lfsp SHARED
    lfsp.cpp            # start-up, hook helpers, log, exports for dx11z and nfs5_enhanced
    config.cpp          # lfsp.ini settings, loading and reloading
    model.cpp           # car models: state per model, geometry rebuild, model hooks
    roof_windows.cpp    # side windows and roof (player and opponents)
    lights.cpp          # lamps, light colour by year, high beam, pop-ups, glow, HUD gauges
    sound.cpp           # own sounds (MCI) and game volume
    input.cpp           # keys
    camera.cpp          # cinematic and action camera, menu camera, camera sound
    world.cpp           # track detail and culling
    traffic.cpp         # traffic count, models, colours, following distance
    carlimit.cpp        # more than 9 cars, replays
    exhaust.cpp         # exhaust smoke on engine damage
    skidmarks.cpp       # skid marks that stay
    debug_model.cpp     # [Debug] Measure: log of the car models
    debug_render.cpp    # [Debug] ClipDiag
    debug_freecam.cpp   # free camera ([Camera] FreeCamKey)
    debug_sim.cpp       # [SimTrace], [Debug] ForceCops and StateLog
    weather.cpp coverage.cpp tiresmoke.cpp
    ../drivers/dx11/src/log_writer.cpp ) # log file written by a thread of its own, shared with dx11z

set_target_properties( lfsp PROPERTIES
    PREFIX ""
    SUFFIX ".asi"
    OUTPUT_NAME "lfsp"
)

# Built-in values: lfsp_defaults.h against config/lfsp.ini, the reads in the code and the start values of the
# variables they set. Runs on every build of lfsp.asi and dx11z, a mismatch stops the build.
find_package( Python3 COMPONENTS Interpreter )
if ( Python3_Interpreter_FOUND )
    add_custom_target( lfsp_check_defaults
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/check_lfsp_defaults.py"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Checking lfsp.ini defaults"
        VERBATIM
    )
    add_dependencies( lfsp lfsp_check_defaults )
    if ( TARGET dx11z )
        add_dependencies( dx11z lfsp_check_defaults )
    endif()
else()
    message( WARNING "Python 3 not found: lfsp/check_lfsp_defaults.py does not run with the build" )
endif()

target_compile_definitions( lfsp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS )
target_link_libraries( lfsp PRIVATE user32 winmm )

if ( MSVC )
    set_property( TARGET lfsp PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" )
    target_compile_options( lfsp PRIVATE /W4 /permissive- /utf-8 /EHsc )
    target_link_options( lfsp PRIVATE /SAFESEH:NO )
else()
    target_compile_options( lfsp PRIVATE -mstackrealign -msse2 -mfpmath=sse )
    target_link_options( lfsp PRIVATE -static -static-libgcc -static-libstdc++ -s -Wl,--enable-stdcall-fixup )
endif()
