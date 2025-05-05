#include "config.h"
#include "multiplayer.h"
#include "spaceship.h"
#include "enet/enet.h"
#include "gtx/easing.hpp"

namespace Net {

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	// Not complete
	ENetPacket* CreateENetPacket(const Protocol::Message& msg, uint32 enet_flag = ENET_PACKET_FLAG_RELIABLE) {
		unsigned int size = 0;
		switch (msg.type) {
		case Protocol::Join:
			break;
		case Protocol::Disconnect:
			break;
		case Protocol::ClientInput:
			size = sizeof(Protocol::ClientInputData);
			break;
		case Protocol::Position:
			size = sizeof(Protocol::PositionData);
			break;
		case Protocol::PlayerState:
			size = sizeof(Protocol::PlayerStateData);
			break;
		case Protocol::SpawnPlayer:
			size = sizeof(Protocol::SpawnPlayerData);
			break;
		case Protocol::SpawnAsteroid:
			size = sizeof(Protocol::SpawnAsteroidData);
			break;
		case Protocol::StartGame:
			break;

		default:
			assert(false);
		}

		ENetPacket* packet = enet_packet_create(nullptr, sizeof(Protocol::Message) + size, enet_flag);

		memcpy(packet->data, &msg, sizeof(Protocol::Message));
		memcpy(packet->data+sizeof(Protocol::Message), msg.data, size);
		
		return packet;
	}

	template<typename T>
	Protocol::Message CreateMessage(T& messageData, Protocol::MessageType type) {
		Protocol::Message msg;
		msg.type = type;
		msg.data = (void*)&messageData;
		return msg;
	}

	// Makes the packet to a message but does not check that the data pointer is correct | data is removed when destroy packet is called.
	Protocol::Message DecodeMessage(ENetPacket* packet) {
		Protocol::Message msg;
		msg.type = ((Protocol::Message*)packet->data)->type;
		msg.data = ((Protocol::Message*)packet->data)+1;
		return msg;
	}


	/**
	* ------------------------------------------------------------------------------------------------
	*/


	struct State {
		bool IsServer = true;
		bool WaitingForOwnPositionAndId = false;
		ENetAddress address;
		ENetHost* host = NULL;
		ENetPeer* peer = NULL;
		std::unordered_map<ENetPeer*, Game::SpaceId> peerToShipId;
		ENetEvent event;
	};
	static State state;
	static unsigned count = 0;

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Init() {
		if (enet_initialize() != 0) {
			printf("Error when initalizing ENet\n");
			exit(EXIT_FAILURE);
		}
		atexit(enet_deinitialize);
	}

	bool& IsServer() {
		return state.IsServer;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartServer() {
		printf("%s: Starting\n", state.IsServer ? "Server" : "Client");

		enet_address_set_host(&state.address, "127.0.0.1");
		state.address.port = 5337;
		
		state.host = enet_host_create(&state.address, 5, 1, 0, 0);

		if (state.host == NULL) {
			printf("Error when creating ENet server\n");
			exit(EXIT_FAILURE);
		}

		printf("%s: Started\n", state.IsServer ? "Server" : "Client");
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopServer() {
		enet_host_destroy(state.host);
	}

	// Add a new player to the world and send id and position of all ships
	void NewPlayerConnect() {
		Game::SpaceId id = Game::ShipManager::CreateShip();

		printf("%s: NewPlayerConnect | id: %d\n", state.IsServer ? "Server" : "Client", (uint32)id);

		auto quat = Game::ShipManager::GetSpaceShip(id).orientation;
		Protocol::SpawnPlayerData SPD = {(uint)id,
										 Game::ShipManager::GetSpaceShip(id).position,
										 {quat.x, quat.y, quat.z, quat.w}
		};
		Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
		auto packet = CreateENetPacket(message);

		// Sends the packet to the new player
		enet_peer_send(state.peer, 0, packet);

		// Sends new ship to all other clients
		for (const auto & pair : state.peerToShipId) {
			enet_peer_send(pair.first, 0, packet);
		}
		enet_host_flush(state.host);

		// Add new player to map
		state.peerToShipId[state.peer] = id;

		for (auto & ship : Game::ShipManager::GetAllSpaceShips()) {
			// Same as new player ship dont send again
			if (ship.id == id || !ship.active) continue;

			auto quat = Game::ShipManager::GetSpaceShip(ship.id).orientation;
			Protocol::SpawnPlayerData SPD = {(uint)ship.id,
											 Game::ShipManager::GetSpaceShip(ship.id).position,
											 {quat.x, quat.y, quat.z, quat.w}
			};
			Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
			auto packet = CreateENetPacket(message);

			// Sends all other ships to the new player
			enet_peer_send(state.peer, 0, packet);
			enet_host_flush(state.host);
		}

		state.peer = NULL;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ClientInputRecieve(Protocol::Message& msg) {
		Protocol::ClientInputData* CID = (Protocol::ClientInputData*)msg.data;

		auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)CID->id);

		printf("%s: Input From Client | \n", state.IsServer ? "Server" : "Client");

		ship.forward = CID->Forward;
		ship.roll = CID->RollRight - CID->RollLeft;
		ship.yaw = CID->Right - CID->Left;
		ship.pitch = CID->PitchUp - CID->PitchDown;
		ship.shoot = CID->Shoot;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void RecievePacket() {		
		auto message = DecodeMessage(state.event.packet);

		switch (message.type) {
		case Protocol::Join:
			break;
		case Protocol::Disconnect:
			break;
		case Protocol::ClientInput:
			ClientInputRecieve(message);
			break;
		case Protocol::Position:
			PositionMessageRecieve(message);
			break;
		case Protocol::PlayerState:
			break;
		case Protocol::SpawnPlayer:
			if (state.WaitingForOwnPositionAndId)
				SetupPlayer(message);
			else
				RespawnMessageRecieve(message); // Not Work yet
			break;
		case Protocol::SpawnAsteroid:
			break;
		case Protocol::StartGame:
			break;
		default:
			break;
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartClient() {
		printf("%s: Starting\n", state.IsServer ? "Server" : "Client");

		state.host = enet_host_create(NULL, 1, 1, 0, 0);

		if (state.host == NULL) {
			printf("Error when creating ENet client\n");
			exit(EXIT_FAILURE);
		}

		printf("%s: Started\n", state.IsServer ? "Server" : "Client");
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopClient() {
		enet_host_destroy(state.host);
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Recieve(double dt) {
		if (state.host == NULL) return;
		// Recieves packets / messages
		if (enet_host_service(state.host, &state.event, 0) > 0)
		{
			switch (state.event.type)
			{
			case ENET_EVENT_TYPE_CONNECT:
				printf ("%s: A new client connected.\n", state.IsServer ? "Server" : "Client");
				state.peer = state.event.peer;

				NewPlayerConnect();

				break;
 
			case ENET_EVENT_TYPE_RECEIVE:
				RecievePacket();
				/* Clean up the packet now that we're done using it. */
				enet_packet_destroy (state.event.packet);
        
				break;
       
			case ENET_EVENT_TYPE_DISCONNECT:
				printf ("%s: disconnected.\n", state.IsServer ? "Server" : "Client");
				Game::ShipManager::DestroyShip(state.peerToShipId[state.event.peer]);
			}
		}



		
	}

	void Send() {
		count++;
		if (state.host == NULL) return;
		// Sends packets server
		if (count % 50 == 0 && state.IsServer) {
			// Sends all ships pos to all clients
			for (const auto& ship : Game::ShipManager::GetAllSpaceShips()) {
				if (!ship.active) continue;

				Protocol::PositionData PD = {(uint32)ship.id,
											 ship.position,
											 ship.linearVelocity,
											 {0.0f,0.0f,0.0f},
											 {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
				auto msg =  Net::CreateMessage(PD, Protocol::Position);
				auto packet = Net::CreateENetPacket(msg);
				enet_host_broadcast(state.host, 0, packet);
			}
		}

		// ------------------


		if (count % 50 == 0 && !state.IsServer) {
			// sends ship input to server
			const auto& ship = Game::ShipManager::GetAllSpaceShips()[Game::ShipManager::GetShipIndexForClientInput()];

			Protocol::ClientInputData CID = {(uint32)ship.id,
				ship.forward > 0,
				ship.yaw < 0,
				ship.yaw > 0,
				ship.roll < 0,
				ship.roll > 0,
				ship.pitch > 0,
				ship.pitch < 0,
				ship.shoot
			};

			auto msg =  Net::CreateMessage(CID, Protocol::ClientInput);
			auto packet = Net::CreateENetPacket(msg);
			enet_host_broadcast(state.host, 0, packet);
			
		} 
		enet_host_flush(state.host);
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Connect() {
		printf("%s: Connecting...\n", state.IsServer ? "Server" : "Client");

		enet_address_set_host(&state.address, "127.0.0.1");
		state.address.port = 5337;

		state.peer = enet_host_connect(state.host, &state.address, 1, 0);

		if (state.peer == NULL) {
			printf("Error when connecting\n");
			exit(EXIT_FAILURE);
		}

		if (enet_host_service(state.host, &state.event, 5000) > 0 && state.event.type == ENET_EVENT_TYPE_CONNECT) {
			printf("%s: Connection succeeded\n", state.IsServer ? "Server" : "Client");
			state.WaitingForOwnPositionAndId = true;
		}
		else {
			enet_peer_reset(state.peer);
			printf("Connection failed\n");
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Disconnect() {
		enet_peer_disconnect(state.peer, 0);

		while(enet_host_service(state.host, &state.event, 3000) > 0) {
			switch (state.event.type) {
			case ENET_EVENT_TYPE_DISCONNECT:
				printf("%s: Disconnected", state.IsServer ? "Server" : "Client");
				Game::ShipManager::Reset();
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				enet_packet_destroy(state.event.packet);
				break;
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void SetupPlayer(Protocol::Message& msg) {
		state.WaitingForOwnPositionAndId = false;
		printf("%s: SetupPlayer\n", state.IsServer ? "Server" : "Client");

		Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;

		printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", SPD->id, SPD->Position.x, SPD->Position.y, SPD->Position.z, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z, SPD->Rotation.w);

		Game::SpaceId IdFromServer = (Game::SpaceId)SPD->id;
		Game::SpaceId NewId;
		while (1) {
			NewId = Game::ShipManager::CreateShip();
			if (NewId == IdFromServer) {
				Game::ShipManager::SetShipForClientInput((uint32)NewId);
				auto& ship = Game::ShipManager::GetSpaceShip(NewId);
				ship.position = SPD->Position;
				ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
				break;
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void RespawnMessageRecieve(Protocol::Message& msg) {
		printf("%s: RespawnMessageRecieve\n", state.IsServer ? "Server" : "Client");

		Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;

		printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", SPD->id, SPD->Position.x, SPD->Position.y, SPD->Position.z, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z, SPD->Rotation.w);

		if (Game::ShipManager::GetSpaceShip((Game::SpaceId)SPD->id).active) {
			// Place Ship at position
			auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)SPD->id);
			ship.position = SPD->Position;
			ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
		}
		else {
			// Ship dont exist/inactive add it and place it at correct position
			while (1) {
				Game::SpaceId NewId = Game::ShipManager::CreateShip();
				if (NewId == (Game::SpaceId)SPD->id) {
					auto& ship = Game::ShipManager::GetSpaceShip(NewId);
					ship.position = SPD->Position;
					ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
					break;
				}
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void PositionMessageRecieve(Protocol::Message& msg) {
		Protocol::PositionData* PD = (Protocol::PositionData*)msg.data;

		// For now skip setting my own position | do deadreckoning?
		if (Game::ShipManager::GetShipIndexForClientInput() != ((Game::SpaceId)PD->id).index) {
			//printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", PD->id, PD->Position.x, PD->Position.y, PD->Position.z, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z, PD->Rotation.w);

			auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)PD->id);
			ship.position = PD->Position;
			ship.orientation = glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z);
		}
		else { // Clients Ship
			auto& ship = Game::ShipManager::GetAllSpaceShips()[Game::ShipManager::GetShipIndexForClientInput()];

			ship.position = glm::mix(ship.position, PD->Position, 0.01f);
			ship.orientation = glm::lerp(ship.orientation, glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z), 0.01f);
		}
	}
}
