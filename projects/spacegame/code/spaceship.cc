#include "config.h"
#include "spaceship.h"
#include "render/input/inputserver.h"
#include "render/cameramanager.h"
#include "render/physics.h"
#include "render/debugrender.h"
#include "render/particlesystem.h"

using namespace Input;
using namespace glm;
using namespace Render;

namespace Game
{
SpaceShip::SpaceShip()
{
    uint32_t numParticles = 2048;
    this->particleEmitterLeft = new ParticleEmitter(numParticles);
    this->particleEmitterLeft->data = {
        .origin = glm::vec4(this->position + (vec3(this->transform[2]) * emitterOffset),1),
        .dir = glm::vec4(glm::vec3(-this->transform[2]), 0),
        .startColor = glm::vec4(0.38f, 0.76f, 0.95f, 1.0f) * 2.0f,
        .endColor = glm::vec4(0,0,0,1.0f),
        .numParticles = numParticles,
        .theta = glm::radians(0.0f),
        .startSpeed = 1.2f,
        .endSpeed = 0.0f,
        .startScale = 0.025f,
        .endScale = 0.0f,
        .decayTime = 2.58f,
        .randomTimeOffsetDist = 2.58f,
        .looping = 1,
        .emitterType = 1,
        .discRadius = 0.020f
    };
    this->particleEmitterRight = new ParticleEmitter(numParticles);
    this->particleEmitterRight->data = this->particleEmitterLeft->data;
}

/*
-------------------------------------------------------------------------------------------------------------
*/

struct State {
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

    SpaceId shipForInput = SpaceId::Invalid();
    Camera* cam = nullptr;
    Input::Keyboard* kbd = nullptr;

    Util::IdPool<SpaceId> spaceShipIds;
    std::vector<SpaceShip> spaceShips;
    std::unordered_map<uint32, SpaceId> physicsIdToSpaceId;


    // - Bullet -------------------------------------------------------------------------------------------
    const float velocity = 25.0f;
    ModelId bulletModel;
    std::vector<Bullet> projectiles;
};

static State state;

void ShipManager::Create() 
{
    state.cam = CameraManager::GetCamera(CAMERA_MAIN);
    state.kbd = Input::GetDefaultKeyboard();
    state.spaceShips.resize(10);


    // - Bullet -------------------------------------------------------------------------------------------
    state.bulletModel = LoadModel("assets/space/bullet.glb");
    state.projectiles.resize(1000);
}
void ShipManager::Update(float dt)
{
    state.spaceShips[state.shipForInput.index].forward = state.kbd->held[Key::W] ? state.kbd->held[Key::Shift] ? 2 : 1 : 0;
    state.spaceShips[state.shipForInput.index].roll = state.kbd->held[Key::A] ? -1 : state.kbd->held[Key::D] ? 1 : 0;
    state.spaceShips[state.shipForInput.index].pitch = state.kbd->held[Key::Up] ? -1 : state.kbd->held[Key::Down] ? 1 : 0;
    state.spaceShips[state.shipForInput.index].yaw = state.kbd->held[Key::Right] ? -1 : state.kbd->held[Key::Left] ? 1 : 0;

    if (state.kbd->pressed[Key::Space]) 
         ShootBullet(state.spaceShips[state.shipForInput.index]);

    for (auto& ship : state.spaceShips)
    {
        if (!ship.active) continue;

        if (ship.forward == 1)
        {
            ship.currentSpeed = mix(ship.currentSpeed, ship.normalSpeed, std::min(1.0f, dt * 90.0f));
        }
        else if (ship.forward == 2) 
        {
            ship.currentSpeed = mix(ship.currentSpeed, ship.boostSpeed, std::min(1.0f, dt * 30.0f));
        }
        else
        {
            ship.currentSpeed = 0;
        }
        vec3 desiredVelocity = vec3(0, 0, ship.currentSpeed);
        desiredVelocity = ship.transform * vec4(desiredVelocity, 0.0f);

        ship.linearVelocity = mix(ship.linearVelocity, desiredVelocity, dt * ship.accelerationFactor);

        float rotX = ship.yaw;
        float rotY = ship.pitch;
        float rotZ = ship.roll;

        ship.position += ship.linearVelocity * dt * 10.0f;

        const float rotationSpeed = 1.8f * dt;
        ship.rotXSmooth = mix(ship.rotXSmooth, rotX * rotationSpeed, dt * ship.cameraSmoothFactor);
        ship.rotYSmooth = mix(ship.rotYSmooth, rotY * rotationSpeed, dt * ship.cameraSmoothFactor);
        ship.rotZSmooth = mix(ship.rotZSmooth, rotZ * rotationSpeed, dt * ship.cameraSmoothFactor);

        quat localOrientation = quat(vec3(-ship.rotYSmooth, ship.rotXSmooth, ship.rotZSmooth));

        ship.orientation = ship.orientation * localOrientation;
        ship.rotationZ -= ship.rotXSmooth;
        ship.rotationZ = clamp(ship.rotationZ, -45.0f, 45.0f);

        mat4 T = translate(ship.position) * (mat4)ship.orientation;
        ship.transform = T * (mat4)quat(vec3(0, 0, ship.rotationZ));
        ship.rotationZ = mix(ship.rotationZ, 0.0f, dt * ship.cameraSmoothFactor);

        // update camera view transform
        vec3 desiredCamPos = ship.position + vec3(ship.transform * vec4(0, ship.camOffsetY, -4.0f, 0));
        ship.camPos = mix(ship.camPos, desiredCamPos, dt * ship.cameraSmoothFactor);

        const float thrusterPosOffset = 0.365f;
        ship.particleEmitterLeft->data.origin = glm::vec4(vec3(ship.position + (vec3(ship.transform[0]) * -thrusterPosOffset)) + (vec3(ship.transform[2]) * ship.emitterOffset), 1);
        ship.particleEmitterLeft->data.dir = glm::vec4(glm::vec3(-ship.transform[2]), 0);
        ship.particleEmitterRight->data.origin = glm::vec4(vec3(ship.position + (vec3(ship.transform[0]) * thrusterPosOffset)) + (vec3(ship.transform[2]) * ship.emitterOffset), 1);
        ship.particleEmitterRight->data.dir = glm::vec4(glm::vec3(-ship.transform[2]), 0);
    
        float t = (ship.currentSpeed / ship.normalSpeed);
        ship.particleEmitterLeft->data.startSpeed = 1.2 + (3.0f * t);
        ship.particleEmitterLeft->data.endSpeed = 0.0f  + (3.0f * t);
        ship.particleEmitterRight->data.startSpeed = 1.2 + (3.0f * t);
        ship.particleEmitterRight->data.endSpeed = 0.0f + (3.0f * t);

    }


    // - Bullet -------------------------------------------------------------------------------------------
    for (auto& bullet : state.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;
        bullet.position = bullet.position + bullet.direction * (state.velocity * dt);

        if (bullet.position.length() > 100000.0f) {
            bullet.direction = glm::vec3(0);
        }

    }
}

void ShipManager::CheckCollisions()
{
    for (auto& ship : state.spaceShips) 
    {
        if (!ship.active) continue;


        glm::mat4 rotation = (glm::mat4)ship.orientation;
        bool hit = false;
        for (int i = 0; i < 8; i++)
        {
            glm::vec3 pos = ship.position;
            glm::vec3 dir = rotation * glm::vec4(glm::normalize(state.colliderEndPoints[i]), 0.0f);
            float len = glm::length(state.colliderEndPoints[i]);
            Physics::RaycastPayload payload = Physics::Raycast(ship.position, dir, len);

            // debug draw collision rays
            Debug::DrawLine(pos, pos + dir * len, 1.0f, glm::vec4(0, 1, 0, 1), glm::vec4(0, 1, 0, 1), Debug::RenderMode::AlwaysOnTop);

            if (payload.hit)
            {
                Debug::DrawDebugText("HIT", payload.hitPoint, glm::vec4(1, 1, 1, 1));
                hit = true;

                // TODO Real respawn
                ship.position = glm::vec3(0);

                break;
            }
        }
    }


    // - Bullet -------------------------------------------------------------------------------------------
    for (auto& bullet : state.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;
        Physics::RaycastPayload payload = Physics::Raycast(bullet.position - bullet.direction, bullet.direction, glm::length((bullet.position + bullet.direction) - (bullet.position - bullet.direction)));

        // debug draw collision rays
        //Debug::DrawLine(bullet.position - bullet.direction, bullet.position + bullet.direction, 1.0f, glm::vec4(0, 1, 0, 1), glm::vec4(0, 1, 0, 1), Debug::RenderMode::AlwaysOnTop);

        if (payload.hit) {
            bullet.direction = {0,0,0};

            // TODO hit logic
        }
    }
}

void ShipManager::Render() {
    state.cam->view = lookAt(state.spaceShips[state.shipForInput.index].camPos, state.spaceShips[state.shipForInput.index].camPos + vec3(state.spaceShips[state.shipForInput.index].transform[2]), vec3(state.spaceShips[state.shipForInput.index].transform[1]));

    for (const auto& ship : state.spaceShips) 
    {
        if (!ship.active) continue;
        RenderDevice::Draw(ship.model, ship.transform);
    }


    // - Bullet -------------------------------------------------------------------------------------------
    for (const auto& bullet : state.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;

        glm::vec3 v = glm::cross(vec3(0,1,0), bullet.direction);
        float angle = acos(glm::dot(vec3(0,1,0), bullet.direction) / (glm::length(vec3(0,1,0)) * glm::length(bullet.direction)));
        glm::mat4 rotmat = glm::rotate(angle, v);
        rotmat[3] = {bullet.position, 1};
        RenderDevice::Draw(state.bulletModel, rotmat);
    }

}

SpaceId ShipManager::CreateShip() 
{
    SpaceId id;

    if (state.spaceShipIds.Allocate(id)) 
    {
        state.spaceShips[id.index].active = true; // Create reset functions for ships
        state.spaceShips[id.index].model = LoadModel("assets/space/spaceship.glb");

        ParticleSystem::Instance()->AddEmitter(state.spaceShips[id.index].particleEmitterLeft);
        ParticleSystem::Instance()->AddEmitter(state.spaceShips[id.index].particleEmitterRight);
    }
    else 
    {
        state.spaceShips[id.index].active = true; // Create reset functions for ships
        ParticleSystem::Instance()->AddEmitter(state.spaceShips[id.index].particleEmitterLeft);
        ParticleSystem::Instance()->AddEmitter(state.spaceShips[id.index].particleEmitterRight);
    }

    return id;
}

void ShipManager::SetShipForClientInput(unsigned int id) 
{
    state.shipForInput = SpaceId::Create(id);
}

int ShipManager::GetShipIndexForClientInput() {
    return state.shipForInput.index;
}

void ShipManager::ShootBullet(const SpaceShip& spaceShip) {
    for (auto& bullet : state.projectiles) {
        if (bullet.direction != glm::vec3(0)) continue;
        vec3 dir = mat4(spaceShip.orientation)[2];
        float speedMult = dot(spaceShip.linearVelocity, dir);
        bullet.position = spaceShip.position + dir;
        bullet.direction = dir + spaceShip.linearVelocity * speedMult * speedMult * speedMult;
        break;
    }
}

}