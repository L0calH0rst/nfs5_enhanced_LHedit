// track_crowns.h – Trees and bushes of the track: which cards with holes are plants, and which of them stand for one crown.

#pragma once

#include <vector>

#include "track_geometry.h"

namespace dx11z
{
    // Share of the light that comes through one card: a plant is one or two cards, but its crown is dense. A fence lets most through.
    constexpr float THROUGH_CROWN = 0.62f, THROUGH_FENCE = 0.8f;

    // Walls and roofs of leaves whose texture has no hole at all: solid for the game, but they go on in cards of leaves and need the same light.
    [[nodiscard]] bool IsLeafWall( const char * image );

    [[nodiscard]] bool IsPlant( const TrackMaterial & material );
    // A texture with holes on something hard: a house front, a bridge, a fence, a sign. The sun lights it from its front only.
    [[nodiscard]] bool IsHard( const TrackMaterial & material );

    // Sets TrackVertex::m_Crown of all plants: the place of the corner in its crown, so the flat cards can be lit as something round.
    void FindCrowns( TrackGeometry & track );
}
