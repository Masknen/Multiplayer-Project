#include "config.h"
#include "multiplayer.h"
#include "spaceship.h"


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
		ENetEvent event;
	};
	static State state;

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
		enet_address_set_host(&state.address, "127.0.0.1");
		state.address.port = 5337;
		
		state.host = enet_host_create(&state.address, 5, 1, 0, 0);

		if (state.host == NULL) {
			printf("Error when creating ENet server\n");
			exit(EXIT_FAILURE);
		}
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
		auto quat = Game::ShipManager::GetSpaceShip(id).orientation;
		Protocol::SpawnPlayerData SPD = {(uint)id,
										 Game::ShipManager::GetSpaceShip(id).position,
										 {quat.x, quat.y, quat.z, quat.w}
		};
		Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
		auto packet = CreateENetPacket(message);
		enet_peer_send(state.peer, 0, packet);


		for (auto & ship : Game::ShipManager::GetAllSpaceShips())
		{
			if (ship.id == id) continue; // Same as new player ship dont send again

			auto quat = Game::ShipManager::GetSpaceShip(id).orientation;
			Protocol::SpawnPlayerData SPD = {(uint)id,
											 Game::ShipManager::GetSpaceShip(id).position,
											 {quat.x, quat.y, quat.z, quat.w}
			};
			Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
			auto packet = CreateENetPacket(message);
			enet_peer_send(state.peer, 0, packet);
		}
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
			break;
		case Protocol::Position:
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
		state.host = enet_host_create(NULL, 1, 1, 0, 0);

		if (state.host == NULL) {
			printf("Error when creating ENet client\n");
			exit(EXIT_FAILURE);
		}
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

	void Update() {
		if (state.host != NULL && enet_host_service(state.host, &state.event, 0) > 0)
		{
			switch (state.event.type)
			{
			case ENET_EVENT_TYPE_CONNECT:
				printf ("A new client connected.\n");
				state.peer = state.event.peer;

				NewPlayerConnect();

				break;
 
			case ENET_EVENT_TYPE_RECEIVE:
				printf ("A packet\n");
				RecievePacket();


				/* Clean up the packet now that we're done using it. */
				enet_packet_destroy (state.event.packet);
        
				break;
       
			case ENET_EVENT_TYPE_DISCONNECT:
				printf ("disconnected.\n");
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Connect() {
		enet_address_set_host(&state.address, "127.0.0.1");
		state.address.port = 5337;

		state.peer = enet_host_connect(state.host, &state.address, 1, 0);

		if (state.peer == NULL) {
			printf("Error when connecting\n");
			exit(EXIT_FAILURE);
		}

		if (enet_host_service(state.host, &state.event, 5000) > 0 && state.event.type == ENET_EVENT_TYPE_CONNECT) {
			printf("Connection succeeded\n");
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

	void SetupPlayer(Protocol::Message& msg) {
		Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;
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
		state.WaitingForOwnPositionAndId = false;
	}

	void RespawnMessageRecieve(Protocol::Message& msg) {
		Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;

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
					Game::ShipManager::SetShipForClientInput((uint32)NewId);
					auto& ship = Game::ShipManager::GetSpaceShip(NewId);
					ship.position = SPD->Position;
					ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
					break;
				}
			}
		}
	}
}
