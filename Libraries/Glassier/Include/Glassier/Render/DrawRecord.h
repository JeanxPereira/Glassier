#pragma once

// What one draw of the render context recorded, for a test to read (the tests' GlassDrawRecord; Tests/Reference/GlassDrivers.h
// keeps that name as an alias).

#include <Glassier/Render/DrawRecords.h>

#include <cstdint>
#include <vector>

namespace Glassier::Render {

struct DrawRecord {
    std::uint8_t textureFunction = 0;
    std::uint32_t indexCount = 0;
    float minX = 0, minY = 0, maxX = 0, maxY = 0;   // the extent of the vertices drawn, in the target's pixels
    // What the draw read: its vertices and indices, the encoded fragment arguments (fragment buffer(1)), the data buffer
    // (fragment buffer(9), empty when none) and the EDR half (fragment buffer(6)).
    std::vector<Vertex> vertices;
    std::vector<std::uint16_t> indices;
    std::vector<std::uint8_t> uniforms;
    std::vector<std::uint8_t> data;
    std::uint16_t edrScale = 0;
    // Where it drew: the target's rectangle (its origin and size) and the level, whose pixels are the rectangle's scaled
    // by levelWidth / surfaceWidth; and unit 0's texture matrix (vertex buffer(3)).
    std::int32_t surfaceX = 0, surfaceY = 0, surfaceWidth = 0, surfaceHeight = 0;
    std::uint32_t level = 0, levelWidth = 0, levelHeight = 0;
    float textureMatrix[4] = {};
    // The blend function its pipeline was made with, and the scissor it was clipped to (Context+0x20 when +0x40 was set).
    std::uint8_t pipelineFunction = 0;
    // An SDF effect's image 0 function (the draw state's +0x11) and the blend function its fragment applies.
    std::uint8_t imageFunction = 0;
    std::uint8_t fragmentBlend = 0;
    bool scissored = false;
    Bounds scissor;
    // Whether the draw reads its target as an input attachment after another draw of the same pass wrote it, and so waited
    // for those writes (a by-region dependency from the colour attachment's writes to the fragment's input attachment
    // reads).
    bool waitsForAttachment = false;
};
} // namespace Glassier::Render
