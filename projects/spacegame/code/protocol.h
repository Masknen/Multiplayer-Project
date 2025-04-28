#include "enet/enet.h"

struct vec3 {float x; float y; float z;};
struct vec4 {float x; float y; float z; float w;};

namespace Protocol {

	enum MessageType : char {
		Join,
		Disconnect,
		ClientInput,
		Position,
		PlayerState,
		SpawnPlayer,
		SpawnAsteroid,
		StartGame,
	};

	struct Message {
		MessageType type;
		void* data;			// It is Data
	};

	struct PositionData {
		unsigned int id;				// It is an id
		vec3 Position;
		vec3 Velocity;
		vec3 Acceleration;
		vec4 Rotation;
	};

	struct PlayerStateData {
		unsigned int id;				// It is an id
		bool Dead;
		bool Respawn;
	};

	struct SpawnPlayerData {
		unsigned int id;				// It is an id
		vec3 Position;
		vec4 Rotation;
	};

	struct ClientInputData {
		unsigned int id;				// It is an id
		bool Forward : 1;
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

	// Not complete
	ENetPacket* CreateENetPacket(const Message& msg, uint32 enet_flag = ENET_PACKET_FLAG_RELIABLE) {
		unsigned int size = 0;
		switch (msg.type) {
		case Join:
			break;
		case Disconnect:
			break;
		case ClientInput:
			size = sizeof(ClientInputData);
			break;
		case Position:
			size = sizeof(PositionData);
			break;
		case PlayerState:
			size = sizeof(PlayerStateData);
			break;
		case SpawnPlayer:
			size = sizeof(SpawnPlayerData);
			break;
		case SpawnAsteroid:
			size = sizeof(SpawnAsteroidData);
			break;
		case StartGame:
			break;

		default:
			assert(false);
		}

		ENetPacket* packet = enet_packet_create(nullptr, sizeof(Message) + size, enet_flag);

		memcpy(packet->data, &msg, sizeof(Message));
		memcpy(packet->data+sizeof(Message), msg.data, size);
		
		return packet;
	}

	template<typename T>
	Message CreateMessage(T& messageData, MessageType type) {
		Message msg;
		msg.type = type;
		msg.data = (void*)&messageData;
		return msg;
	}

	// Makes the packet to a message but does not check that the data pointer is correct | data is removed when destroy packet is called.
	Message DecodeMessage(ENetPacket* packet) {
		Message msg;
		msg.type = ((Message*)packet->data)->type;
		msg.data = ((Message*)packet->data)+1;
		return msg;
	}
}