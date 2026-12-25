// track_images.h – What the baked light needs from the files of a track besides its shape: mean colour of the textures, the road.

#pragma once

#include "track_geometry.h"

#include <array>
#include <string>
#include <vector>

namespace dx11z
{
    // A file of the game as a whole, unpacked when it is packed.
    bool ReadWholeFile( const std::string & path, std::vector<std::uint8_t> & out );

    // Mean colours of the textures in 'path' (.fsh, packed or not) into TrackMaterial::m_Albedo, all together as bright as the fixed
    // values there (real ones are too bright in narrow canyons). 'whole': numbers of the materials with holes whose texture has none.
    // False when the file is not readable, then nothing is changed.
    bool ReadTrackImages( const std::string & path, TrackGeometry & track, std::vector<std::uint32_t> & whole );

    // Points on the middle of the road ('SimD', some 6 metres apart). 'file' as in ReadTrackGeometry.
    void ReadTrackRoad( const std::uint8_t * container, const std::uint8_t * file, std::vector<std::array<float, 3>> & out );
}
