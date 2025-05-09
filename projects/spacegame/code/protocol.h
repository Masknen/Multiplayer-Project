#pragma once

namespace Protocol {
using namespace glm;

enum MessageType : char {
	Join,
	Disconnect,
	ClientInput,
	Position,
	PlayerState,
	SpawnPlayer,
    SpawnProjectile,
	SpawnAsteroid,
	StartGame,
};

struct Message {
	MessageType type;
	unsigned timeStamp;
	void* data;// It is Data
};

// When you join the server sends this message to tell you which ship is yours. SpawnPlayerData Tells where. JoinData and SpawnPlayerData can be sent in any order.
struct JoinData {
	unsigned int id; 
};

struct DisconnectData {
    unsigned int id;
};

struct PositionData {
	unsigned int id;// It is an id
	vec3 Position;
	vec3 Velocity;
	vec4 Rotation;
};

struct PlayerStateData {
	unsigned int id;// It is an id
	bool Dead;
	bool Respawn;
};

struct SpawnPlayerData {
	unsigned int id;// It is an id
	vec3 Position;
	vec4 Rotation;
};

struct SpawnProjectileData {
    vec3 position;
    vec3 direction;
    float velocity;
};

struct ClientInputData {
	unsigned int id;// It is an id
	bool Forward : 1;
	bool Boost : 1;
	bool Left : 1;
	bool Right : 1;
	bool RollLeft : 1;
	bool RollRight : 1;
	bool PitchUp : 1;
	bool PitchDown : 1;
	bool Shoot : 1;
};

// Send at startup to  make sure all asteroid on all clients are in same place
struct SpawnAsteroidData { 
	vec3 Position;
	vec4 Rotation;
	unsigned int modelId;
	unsigned int physicsId;
};
}