#pragma once
#include "core/idpool.h"
#include "render/physics.h"

namespace Net
{
	struct ShipInput;
	struct ShipSnapshot;
}

namespace Render
{
    struct ParticleEmitter;
}

namespace Game
{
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

struct SpaceShip
{
    SpaceId id = SpaceId::Invalid();
    bool active = false;
    unsigned short forward = 0;
    short roll = 0;
    short yaw = 0;
    short pitch = 0;
    bool shoot = false;

    glm::vec3 position = glm::vec3(0, 0, 0);
    glm::quat orientation = glm::identity<glm::quat>();
    
    glm::vec3 linearVelocity = glm::vec3(0);
    
    glm::mat4 transform = glm::mat4(1);


    const float normalSpeed = 1.0f;
    const float boostSpeed = normalSpeed * 2.0f;
    const float accelerationFactor = 1.0f;
    

    glm::vec3 camPos = glm::vec3(0, 1.0f, -2.0f);
    const float camOffsetY = 1.0f;
    const float cameraSmoothFactor = 5.0f;


    float currentSpeed = 0.0f;

    float rotationZ = 0;
    float rotXSmooth = 0;
    float rotYSmooth = 0;
    float rotZSmooth = 0;

    Physics::ColliderId colliderId;
    Render::ParticleEmitter* particleEmitterLeft = nullptr;
    Render::ParticleEmitter* particleEmitterRight = nullptr;
    float emitterOffset = -0.5f;
    
    SpaceShip();
};

struct Bullet {
    glm::vec3 position = {0,0,0};
    glm::vec3 direction = {0,0,0}; // If direction 0,0,0 bullet is inactive
    float velocity = 25.0f;
};

struct World {
	Util::IdPool<SpaceId> spaceShipIds;

    std::vector<SpaceShip> spaceShips;
    // - Bullet -------------------------------------------------------------------------------------------
    std::vector<Bullet> projectiles;
};

namespace ShipManager {

    // the Client Instance
    World& Instance();

    // Create the ShipManager
    void Create();
    World Create(int bulletAlloc);

    // Resets all the ships | Destroys every ship
    void Reset();

    // Creates a ship and adds it to the vector
    SpaceId CreateShip(World& state);
    // Creates a ship with this id or resets the ship with this id
    SpaceShip& CreateShip(World& state, SpaceId id);
    void DestroyShip(SpaceId id);
    SpaceShip& GetSpaceShip(SpaceId id);

    std::vector<SpaceShip>& GetAllSpaceShips();

    // Specify which ship is to recieve input from client
    void SetShipForClientInput(unsigned int id);
    int GetShipIndexForClientInput();

    // Updates All The ships
    // For server | Physics update?
    void Update(float dt, World& state, std::vector<Net::ShipInput>& latestShipInputs, std::vector<Net::ShipSnapshot>& currentSnapshot);
    void CheckCollisions(World& state, std::vector<Net::ShipSnapshot>& currentSnapshot);

    void UpdateClient(float dt);

    void RespawnShip(SpaceShip& ship);

    void ProjectiveBlending(SpaceShip& ship, float dt);

    // Renders All the ships
    void Render();


    // - Bullet -------------------------------------------------------------------------------------------
    
    // Shoot bullet
    std::pair<unsigned, unsigned> ShootBullet(World& state, const SpaceShip& spaceShip);
    // The index is used to snap a bullet to it's correct position due to lag and input prediction
    void                          ShootBullet(const glm::vec3& pos, const glm::vec3& dir, const float velocity, int index = -1);

    std::vector<Bullet>& GetProjectiles();

};



}