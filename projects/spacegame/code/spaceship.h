#pragma once
#include "render/model.h"
#include "core/idpool.h"

namespace Render
{
    struct ParticleEmitter;
}

namespace Game
{

struct SpaceShip
{
    glm::vec3 position = glm::vec3(0);
    glm::quat orientation = glm::identity<glm::quat>();
    glm::vec3 camPos = glm::vec3(0, 1.0f, -2.0f);
    glm::mat4 transform = glm::mat4(1);
    glm::vec3 linearVelocity = glm::vec3(0);

    const float normalSpeed = 1.0f;
    const float boostSpeed = normalSpeed * 2.0f;
    const float accelerationFactor = 1.0f;
    const float camOffsetY = 1.0f;
    const float cameraSmoothFactor = 10.0f;

    float currentSpeed = 0.0f;

    float rotationZ = 0;
    float rotXSmooth = 0;
    float rotYSmooth = 0;
    float rotZSmooth = 0;

    Render::ModelId model;
    Render::ParticleEmitter* particleEmitterLeft;
    Render::ParticleEmitter* particleEmitterRight;
    float emitterOffset = -0.5f;
    
    SpaceShip();

    void Update(float dt);

    bool CheckCollisions();
    
    const glm::vec3 colliderEndPoints[8] = {
        glm::vec3(-1.10657, -0.480347, -0.346542),  // right wing
        glm::vec3(1.10657, -0.480347, -0.346542),  // left wing
        glm::vec3(-0.342382, 0.25109, -0.010299),   // right top
        glm::vec3(0.342382, 0.25109, -0.010299),   // left top
        glm::vec3(-0.285614, -0.10917, 0.869609), // right front
        glm::vec3(0.285614, -0.10917, 0.869609), // left front
        glm::vec3(-0.279064, -0.10917, -0.98846),   // right back
        glm::vec3(0.279064, -0.10917, -0.98846)   // right back
    };
};

struct SpaceId
{
    uint32_t index : 22; // 4M concurrent lights
    uint32_t generation : 10; // 1024 generations per index

    static SpaceId Create(uint32_t id)
    {
        SpaceId ret;
        ret.index = id & 0x003FFFFF;
        ret.generation = (id & 0xFFC0000) >> 22;
        return ret;
    }
    static SpaceId Create(uint32_t index, uint32_t generation)
    {
        SpaceId ret;
        ret.index = index;
        ret.generation = generation;
        return ret;
    }
    explicit constexpr operator uint32_t() const
    {
        return ((generation << 22) & 0xFFC0000) + (index & 0x003FFFFF);
    }
    static constexpr SpaceId Invalid()
    {
        return { 0xFFFFFFFF, 0xFFFFFFFF };
    }
    constexpr uint32_t HashCode() const
    {
        return index;
    }
    const bool operator==(const SpaceId& rhs) const { return uint32_t(*this) == uint32_t(rhs); }
    const bool operator!=(const SpaceId& rhs) const { return uint32_t(*this) != uint32_t(rhs); }
    const bool operator<(const SpaceId& rhs) const { return index < rhs.index; }
    const bool operator>(const SpaceId& rhs) const { return index > rhs.index; }
};


class ShipManager {
    Util::IdPool<SpaceId> spaceShipIds;
    std::vector<SpaceShip> spaceShips;

    SpaceId CreateShip();

    void Update();

    void Render();

};

}