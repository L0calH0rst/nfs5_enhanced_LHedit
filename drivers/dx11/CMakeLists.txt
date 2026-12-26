# dx11z.dll, a THRASH driver on Direct3D 11.
if ( MSVC )
    set( DX11Z_EXPORTS exports_msvc.def )
else()
    set( DX11Z_EXPORTS exports.def )
endif()

add_library( dx11z SHARED
    src/batch_bounds.cpp
    src/baked_light.cpp
    src/car_refl_vertices.cpp
    src/cpu_profile.cpp
    src/driver.cpp
    src/driver_ao.cpp
    src/driver_bake.cpp
    src/driver_car.cpp
    src/driver_carrefl.cpp
    src/driver_config.cpp
    src/driver_debug.cpp
    src/driver_draw.cpp
    src/driver_frame.cpp
    src/driver_hooks.cpp
    src/driver_lamps.cpp
    src/driver_leaves.cpp
    src/driver_lights.cpp
    src/driver_pipeline.cpp
    src/driver_reflect.cpp
    src/driver_spritelight.cpp
    src/driver_gauges.cpp
    src/driver_particlelayer.cpp
    src/particle_layer.cpp
    src/driver_state.cpp
    src/driver_sundisc.cpp
    src/driver_sunshadow.cpp
    src/driver_texture.cpp
    src/driver_seawaves.cpp
    src/driver_watertrack.cpp
    src/driver_weather.cpp
    src/driver_hdr.cpp
    src/driver_wet.cpp
    src/driver_window.cpp
    src/formats.cpp
    src/frame_log.cpp
    src/crash_parts.cpp
    src/grass_draw.cpp
    src/grass_throw.cpp
    src/leaf_draw.cpp
    src/leaf_litter.cpp
    src/log_writer.cpp
    src/texture_cache.cpp
    src/paint_mask.cpp
    src/state_cache_check.cpp
    src/sun_shadow.cpp
    src/loose_light.cpp
    src/menu_baker.cpp
    src/track_prep.cpp
    src/track_bake.cpp
    src/track_bake_file.cpp
    src/track_baker.cpp
    src/track_geometry.cpp
    src/track_ground.cpp
    src/track_images.cpp
    src/track_light.cpp
    src/track_rays.cpp
    src/track_crowns.cpp
    src/thrash_exports.cpp
    ${DX11Z_EXPORTS}
)

set_target_properties( dx11z PROPERTIES
    PREFIX ""
    OUTPUT_NAME "dx11z"
)

target_compile_definitions( dx11z PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00 )
target_link_libraries( dx11z PRIVATE d3d11 dxgi uuid d3dcompiler dwmapi )

if ( MSVC )
    set_property( TARGET dx11z PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" )
    target_compile_definitions( dx11z PRIVATE _CRT_SECURE_NO_WARNINGS )
    target_compile_options( dx11z PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /WX )
    # dx11z.map next to the DLL: function names for the CPU profile ([Debug] FrameLogProfile).
    target_link_options( dx11z PRIVATE /SAFESEH:NO /MAP )
else()
    target_compile_options( dx11z PRIVATE -mstackrealign -msse2 -mfpmath=sse )
    target_compile_options( dx11z PRIVATE -Wall -Wextra -Wno-cast-function-type -Wno-missing-field-initializers )
    target_link_options( dx11z PRIVATE -static -static-libgcc -static-libstdc++ -s )
endif()