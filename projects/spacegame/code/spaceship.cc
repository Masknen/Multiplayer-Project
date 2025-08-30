#include "config.h"
#include "spaceship.h"
#include "multiplayer.h"
#include "core/cvar.h"

#include "core/random.h"
#include "render/cameramanager.h"
#include "render/debugrender.h"
#include "render/model.h"
#include "render/particlesystem.h"
#include "render/renderdevice.h"
#include "render/input/inputserver.h"
#include "render/input/keyboard.h"

using namespace glm;
using namespace Render;

namespace Game
{
static World state;

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

const float bulletVelocity = 25.0f;

// Models to render
static Render::ModelId shipModel;
static ModelId bulletModel;

static SpaceId shipForInput = SpaceId::Invalid();

static std::unordered_map<uint32, SpaceId> physicsIdToSpaceId;

static const glm::vec3 colliderEndPoints[8] = {
    glm::vec3(-1.10657, -0.480347, -0.346542),  // right wing
    glm::vec3(1.10657, -0.480347, -0.346542),  // left wing
    glm::vec3(-0.342382, 0.25109, -0.010299),   // right top
    glm::vec3(0.342382, 0.25109, -0.010299),   // left top
    glm::vec3(-0.285614, -0.10917, 0.869609), // right front
    glm::vec3(0.285614, -0.10917, 0.869609), // left front
    glm::vec3(-0.279064, -0.10917, -0.98846),   // right back
    glm::vec3(0.279064, -0.10917, -0.98846)   // right back
};
static const glm::vec3 spawnPoints[10] = {
    vec3(0.0f,0.0f,0.0f),
    vec3(2.5f,-1.5f,25.0f),
    vec3(13.0f,24.0f,-7.4f),
    vec3(-29.0f,4.5f,-16.5f),
    vec3(18.0f,-12.0f,-22.5f),
    vec3(8.0f,-20.0f,-1.0f),
    vec3(-23.0f,-23.0f,7.0f),
    vec3(-20.0f,24.0f,19.0f),
    vec3(-25.0f,-40.0f,-35.0f),
    vec3(-27.0f,2.0f,8.5f)
};

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

SpaceShip::SpaceShip()
{
    state.spaceShipIds.Allocate(id);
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

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/


World& ShipManager::Instance() {
    return state;
}

void ShipManager::Create() {
    state.spaceShips.resize(10);
    shipModel = LoadModel("assets/space/spaceship.glb");

    // - Bullet -------------------------------------------------------------------------------------------
    state.projectiles.resize(1000);
    bulletModel = LoadModel("assets/space/laser.glb");
}

World ShipManager::Create(int bulletAlloc) {
    World world;
    for (auto ship : state.spaceShips) {
	    world.spaceShips.push_back(ship);
    }

    // - Bullet -------------------------------------------------------------------------------------------
    world.projectiles.resize(bulletAlloc);

    return world;
}

void ShipManager::Reset() {
    for (auto& ship : state.spaceShips) {
	    if (ship.active)
            DestroyShip(ship.id);
    }
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::Update(float dt, World& world, std::vector<Net::ShipInput>& latestShipInputs, std::vector<Net::ShipSnapshot>& currentSnapshot) {
    for (auto& ship : world.spaceShips) {
        if (!ship.active) continue;
        Net::ShipInput& shipInput = latestShipInputs[ship.id.index];

        { // Shoot bullet
	        if (shipInput.Shoot) {
		        currentSnapshot[ship.id.index].shotABullet = true;
                shipInput.shootBulletsIndex = ShootBullet(world, ship);
	        }
        }


        if (shipInput.Forward) {
            if (shipInput.Boost) {
				ship.currentSpeed = mix(ship.currentSpeed, ship.boostSpeed, std::min(1.0f, dt * 30.0f));
            }
            else {
				ship.currentSpeed = mix(ship.currentSpeed, ship.normalSpeed, std::min(1.0f, dt * 90.0f));
            }
        }
        else {
            ship.currentSpeed = 0;
        }

        vec3 desiredVelocity = vec3(0, 0, ship.currentSpeed);
        desiredVelocity = ship.transform * vec4(desiredVelocity, 0.0f);
        ship.linearVelocity = mix(ship.linearVelocity, desiredVelocity, dt * ship.accelerationFactor);

        float rotX = shipInput.Left - shipInput.Right;
        float rotY = shipInput.PitchUp - shipInput.PitchDown;
        float rotZ = shipInput.RollRight - shipInput.RollLeft;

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

        
        ship.transform = {
        	normalize(ship.transform[0]),
            normalize(ship.transform[1]),
            normalize(ship.transform[2]),
            ship.transform[3]
        };
        Physics::SetTransform(ship.colliderId, ship.transform);
    }


    // - Bullet -------------------------------------------------------------------------------------------
    for (auto& bullet : world.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;

        bullet.position += bullet.direction * (bulletVelocity * dt);

        if (dot(bullet.position, bullet.position) > 10000.0f) {
            bullet.direction = glm::vec3(0);
        }
    }
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::CheckCollisions(World& world, std::vector<Net::ShipSnapshot>& currentSnapshot) {
    for (auto& ship : world.spaceShips) {
        if (!ship.active) continue;

        glm::mat4 rotation = (glm::mat4)ship.orientation;
        for (auto colliderEndPoint : colliderEndPoints) {
            glm::vec3 pos = ship.position;
            glm::vec3 dir = rotation * glm::vec4(glm::normalize(colliderEndPoint), 0.0f);
            float len = glm::length(colliderEndPoint);
            Physics::RaycastPayload payload = Physics::Raycast(ship.position, dir, len, 2);

            // debug draw collision rays
            //Debug::DrawLine(pos, pos + dir * len, 1.0f, glm::vec4(0, 1, 0, 1), glm::vec4(0, 1, 0, 1), Debug::RenderMode::AlwaysOnTop);

            if (payload.hit) {
                //Debug::DrawDebugText("HIT", payload.hitPoint, glm::vec4(1, 1, 1, 1));
                RespawnShip(ship);
                currentSnapshot[ship.id.index].respawned = true;
                break;
            }
        }
    }

    // - Bullet -------------------------------------------------------------------------------------------
    for (auto& bullet : world.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;
        Physics::RaycastPayload payload = Physics::Raycast(bullet.position - normalize(bullet.direction),  normalize(bullet.direction), glm::length((bullet.position +  normalize(bullet.direction)) - (bullet.position -  normalize(bullet.direction))), 0);

        // debug draw collision rays
        //Debug::DrawLine(bullet.position - bullet.direction, bullet.position + bullet.direction, 1.0f, glm::vec4(0, 1, 0, 1), glm::vec4(0, 1, 0, 1), Debug::RenderMode::AlwaysOnTop);

        if (payload.hit) {
            bullet.direction = {0,0,0};

            if (physicsIdToSpaceId.contains((uint32)payload.collider)) {
                RespawnShip(world.spaceShips[physicsIdToSpaceId[(uint32)payload.collider].index]);
                currentSnapshot[physicsIdToSpaceId[(uint32)payload.collider].index].respawned = true;
            }
        }
    }
}

void InputPrediction(SpaceShip& ship, float dt) {
    Input::Keyboard* kbd = Input::GetDefaultKeyboard();
	Net::ShipInput shipInput = {
		{0,0},
		0,
		kbd->held[Input::Key::W],
		kbd->held[Input::Key::Shift],
        kbd->held[Input::Key::Left],
        kbd->held[Input::Key::Right],
        kbd->held[Input::Key::A],
        kbd->held[Input::Key::D],
        kbd->held[Input::Key::Down],
        kbd->held[Input::Key::Up],
        kbd->held[Input::Key::Space],
	};

	//TODO
    { // Shoot bullet
        if (shipInput.Shoot) {
            //ShipManager::ShootBullet(ship.position, ship.transform[2], 25);
        }
    }


    if (shipInput.Forward) {
        if (shipInput.Boost) {
			ship.currentSpeed = mix(ship.currentSpeed, ship.boostSpeed, std::min(1.0f, dt * 30.0f));
        }
        else {
			ship.currentSpeed = mix(ship.currentSpeed, ship.normalSpeed, std::min(1.0f, dt * 90.0f));
        }
    }
    else {
        ship.currentSpeed = 0;
    }

    vec3 desiredVelocity = vec3(0, 0, ship.currentSpeed);
    desiredVelocity = ship.transform * vec4(desiredVelocity, 0.0f);
    ship.linearVelocity = mix(ship.linearVelocity, desiredVelocity, dt * ship.accelerationFactor);

    float rotX = shipInput.Left - shipInput.Right;
    float rotY = shipInput.PitchUp - shipInput.PitchDown;
    float rotZ = shipInput.RollRight - shipInput.RollLeft;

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

    auto latestPositions = Net::GetLatestPositions()[ship.id.index];
    float dst = distance(latestPositions.position, ship.position);

    int currentTimeStamp = Net::GetClientPreviousSnapshot()[ship.id.index].timeStamp;
    // The clients time stamp when it recieved a packet from the server
    int ReceivedTimeStamp = latestPositions.clientTimeStamp;

    if ((currentTimeStamp - ReceivedTimeStamp) < 2){
	    ship.position =  mix(ship.position, latestPositions.position, dt*2.0f*dst);
    }
    if ((currentTimeStamp - ReceivedTimeStamp) < 2 && dot(latestPositions.orientation, ship.orientation) < 1.0f)
        ship.orientation = slerp(ship.orientation, latestPositions.orientation, dt*1.0f);
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::UpdateClient(float dt) {
    // update camera view transform
    for (auto& ship : state.spaceShips) {
        if (!ship.active) continue;
        Net::GetLatestPositions()[ship.id.index].time += dt; // Adds dt to time for use in projecting rotations and positions


        if (ship.id == shipForInput)
			InputPrediction(ship, dt);
        else
    		ProjectiveBlending(ship, dt);

		{
		    ship.transform = translate(ship.position) * (mat4)ship.orientation;
		    vec3 desiredCamPos = ship.position + vec3(ship.transform * vec4(0, ship.camOffsetY, -4.0f, 0));

		    ship.camPos = mix(ship.camPos, desiredCamPos, dt * ship.cameraSmoothFactor);

		    // Particle system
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
    }


    // Update client bullets
    for (auto& bullet : state.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;

        bullet.position += bullet.direction * (bullet.velocity * dt); 

        if (dot(bullet.position, bullet.position) > 10000.0f) {
            bullet.direction = glm::vec3(0);
        }
    }
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::RespawnShip(SpaceShip& ship) {
    int spawnPointIndex = Core::FastRandom() % 10;
    ship.position = spawnPoints[spawnPointIndex];
    ship.linearVelocity = {0,0,0};
    ship.orientation = quatLookAt(normalize(ship.position + vec3(0,1,0)), {0,0,1});
    ship.camPos = ship.position - vec3(0,0,200);
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::ProjectiveBlending(SpaceShip& ship, float dt) {
    vec3 A = (Net::GetClientCurrentSnapshot()[ship.id.index].linearVelocity - Net::GetClientPreviousSnapshot()[ship.id.index].linearVelocity) * 64.0f * 10.0f;

    vec3 Vb = ship.linearVelocity + (Net::GetLatestPositions()[ship.id.index].linearVelocity - ship.linearVelocity) * (Net::GetLatestPositions()[ship.id.index].time / (float)Net::timeStep);

    vec3 Pt = ship.position + (Vb * 10.0f * Net::GetLatestPositions()[ship.id.index].time) + 0.5f * (A * Net::GetLatestPositions()[ship.id.index].time * Net::GetLatestPositions()[ship.id.index].time);
    vec3 Pp = Net::GetLatestPositions()[ship.id.index].position + Net::GetLatestPositions()[ship.id.index].linearVelocity * Net::GetLatestPositions()[ship.id.index].time * 10.0f + 0.5f * (A * Net::GetLatestPositions()[ship.id.index].time * Net::GetLatestPositions()[ship.id.index].time);

    vec3 Qt;
    if (Net::GetLatestPositions()[ship.id.index].time / (float)Net::timeStep < 1) {
		Qt = Pt + (Pp - Pt)*(Net::GetLatestPositions()[ship.id.index].time / (float)Net::timeStep);
		ship.orientation = glm::slerp(ship.orientation, Net::GetLatestPositions()[ship.id.index].orientation, Net::GetLatestPositions()[ship.id.index].time / (float)Net::timeStep);
    }else {
		Qt = Pp;
		ship.orientation = Net::GetLatestPositions()[ship.id.index].orientation;

    }
    ship.position = Qt;


}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::Render() {
    if (shipForInput != SpaceId::Invalid())
        CameraManager::GetCamera(CAMERA_MAIN)->view = lookAt(state.spaceShips[shipForInput.index].camPos, state.spaceShips[shipForInput.index].camPos + vec3(state.spaceShips[shipForInput.index].transform[2]), vec3(state.spaceShips[shipForInput.index].transform[1]));

    for (const auto& ship : state.spaceShips) {
        if (!ship.active) continue;
        RenderDevice::Draw(shipModel, ship.transform);
        //char pos[255];
        //sprintf(pos, "%f %f %f", ship.position.x, ship.position.y, ship.position.z);
        //Debug::DrawDebugText(pos, ship.position + (vec3)ship.transform[1], {1,1,1,1});
    }

    // - Bullet ---------------------------------------------------------------------------------------------
    for (const auto& bullet : state.projectiles) {
        if (bullet.direction == glm::vec3(0)) continue;

        glm::vec3 v = glm::cross(vec3(0,0,1), bullet.direction);
        float angle = acos(glm::dot(vec3(0,0,1), bullet.direction) / (glm::length(vec3(0,0,1)) * glm::length(bullet.direction)));
        glm::mat4 rotmat = glm::rotate(angle, v);
        rotmat[3] = {bullet.position, 1};
        RenderDevice::Draw(bulletModel, rotmat);
    }

    // - SpawnPoints ----------------------------------------------------------------------------------------
    for (int i = 0; i < 10; i++) {
        Debug::DrawLine(spawnPoints[i] - vec3(1.0f, 0.0f, 0.0f), spawnPoints[i] + vec3(1.0f, 0.0f, 0.0f), 1, {0,0,1,1}, {0,0,1,1});
        Debug::DrawLine(spawnPoints[i] - vec3(0.0f, 1.0f, 0.0f), spawnPoints[i] + vec3(0.0f, 1.0f, 0.0f), 1, {0,0,1,1}, {0,0,1,1});
        Debug::DrawLine(spawnPoints[i] - vec3(0.0f, 0.0f, 1.0f), spawnPoints[i] + vec3(0.0f, 0.0f, 1.0f), 1, {0,0,1,1}, {0,0,1,1});
    }

    char val = '0';
    auto r_show_snapshots = Core::CVarCreate({ "r_show_snapshots", &val, Core::CVar_Int, nullptr});
    bool showSnapshots = (bool)Core::CVarReadInt(r_show_snapshots);
    if (showSnapshots) {
        for (const auto& snapshot : Net::GetClientSnapshot()) {
            for (const auto& shipSnapshot : snapshot) {
                Debug::DrawBox(shipSnapshot.position, shipSnapshot.orientation, 1, { 1,1,1,1 }, Debug::WireFrame);
            }
        }
    }
    auto r_show_latest_only = Core::CVarCreate({ "r_show_latest_only", &val, Core::CVar_Int, nullptr });
    bool showLatestOnly = (bool)Core::CVarReadInt(r_show_latest_only);
    if (showLatestOnly) {
        for (auto& ship : state.spaceShips) {
            if (!ship.active) continue;
            Debug::DrawBox(Net::GetLatestPositions()[ship.id.index].position, Net::GetLatestPositions()[ship.id.index].orientation, 1, { 1,0,0,1 }, Debug::WireFrame);
        }
    }

    auto r_show_server_snapshot = Core::CVarCreate({ "r_show_server_snapshot", &val, Core::CVar_Int, nullptr });
    bool showServerSnapshot = (bool)Core::CVarReadInt(r_show_latest_only);
    if (showServerSnapshot) {
        for (const auto& snapshot : Net::GetServerCurrentSnapshot()) {
            Debug::DrawBox(snapshot.position, snapshot.orientation, 1, { 0,0,1,1 }, Debug::WireFrame);
        }
    }
    
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

SpaceId ShipManager::CreateShip(World& world) {
	for (auto & ship : world.spaceShips) {
        if (ship.active) continue;

        ship.active = true; // Create reset functions for ships
        ship.colliderId = Physics::CreateCollider(Physics::LoadColliderMesh("assets/space/spaceship_physics_scaled_down.glb"), glm::identity<mat4>(), 1);
        physicsIdToSpaceId[(uint32)ship.colliderId] = ship.id;
        Physics::SetActive(ship.colliderId, true);
        ParticleSystem::Instance()->AddEmitter(ship.particleEmitterLeft);
        ParticleSystem::Instance()->AddEmitter(ship.particleEmitterRight);
        RespawnShip(ship);
		return ship.id;
	}
    return SpaceId::Invalid();
}
SpaceShip& ShipManager::CreateShip(World& world, SpaceId id) {
    auto& ship = world.spaceShips[id.index];
    if (!ship.active) {
		ship.colliderId = Physics::CreateCollider(Physics::LoadColliderMesh("assets/space/spaceship_physics_scaled_down.glb"), glm::identity<mat4>(), 1);
		physicsIdToSpaceId[(uint32)ship.colliderId] = ship.id;
    }
    ship.active = true; // Create reset functions for ships
    Physics::SetActive(ship.colliderId, true);
    ParticleSystem::Instance()->AddEmitter(ship.particleEmitterLeft);
    ParticleSystem::Instance()->AddEmitter(ship.particleEmitterRight);
    RespawnShip(ship);
	return ship;
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

// Not Good doesnt repurpose the collider;
void ShipManager::DestroyShip(SpaceId id) {
    state.spaceShips[id.index].active = false;
    Physics::SetActive(state.spaceShips[id.index].colliderId, false);
    ParticleSystem::Instance()->RemoveEmitter(state.spaceShips[id.index].particleEmitterLeft);
    ParticleSystem::Instance()->RemoveEmitter(state.spaceShips[id.index].particleEmitterRight);
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

SpaceShip& ShipManager::GetSpaceShip(SpaceId id) {
    return state.spaceShips[id.index];
}

std::vector<SpaceShip>& ShipManager::GetAllSpaceShips() {
    return state.spaceShips;
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

void ShipManager::SetShipForClientInput(unsigned int id) {
    shipForInput = SpaceId::Create(id);
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

int ShipManager::GetShipIndexForClientInput() {
    return shipForInput.index;
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

// Server
std::pair<unsigned, unsigned> ShipManager::ShootBullet(World& world, const SpaceShip& spaceShip) {
    short n = -1;
    std::pair<unsigned, unsigned> pair;
    int i = -1;
    for (auto& bullet : world.projectiles) {
        i++;
        if (bullet.direction != glm::vec3(0) || n > 2) continue;

        if (n < 0) pair.first = i;
        if (n > 0) pair.second = i;

        vec3 dir = spaceShip.transform[2];
        vec3 left = spaceShip.transform[0];
        float speedMult = dot(spaceShip.linearVelocity, dir);
        bullet.position = spaceShip.position + dir + left * (0.23f * n);
        bullet.direction = dir * (speedMult) + dir;
        n++;
        n++;
    }
    return pair;
}

void ShipManager::ShootBullet(const glm::vec3& pos, const glm::vec3& dir, const float velocity, int index) {
    if (index == -1) {
        for (auto& bullet : state.projectiles) {
            if (bullet.direction != glm::vec3(0)) continue;

            bullet.position = pos;
            bullet.direction = dir;
            bullet.velocity = velocity;
            break;
        }
    } else {
        state.projectiles[index].position = pos;
        state.projectiles[index].direction = dir;
        state.projectiles[index].velocity = velocity;
    }
}

std::vector<Bullet>& ShipManager::GetProjectiles() {
    return state.projectiles;
}

/**
* -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
*/

}