#include "config.h"
#include "multiplayer.h"
#include <thread>
#include "spaceship.h"
#include "enet/enet.h"
#include "gtx/easing.hpp"
#include "render/debugrender.h"
#include "render/input/inputserver.h"
#include "render/input/keyboard.h"

namespace Net {

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	// Not complete
	ENetPacket* CreateENetPacket(const Protocol::Message& msg, uint32 enet_flag = ENET_PACKET_FLAG_RELIABLE) {
		unsigned int size = 0;
		switch (msg.type) {
		case Protocol::Join:
			size = sizeof(Protocol::JoinData);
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
		std::vector<ShipInput> latestShipInput; // For Server
		unsigned snapshotIndex = 0;
		std::vector<std::vector<ShipSnapshot>> snapshots; // Taken at fixed intervals on both client and server

		std::thread t;
		unsigned tps = 0;

		double accumulator = 0.0; // Client

		bool IsServer = true;
		bool WaitingForOwnPositionAndId = false;
		ENetAddress address;
		ENetHost* server = NULL; // Local Server
		ENetHost* client = NULL; // Local Client
		ENetPeer* peer = NULL; // Peer a.k.a. Client to Server
		std::unordered_map<ENetPeer*, Game::SpaceId> peerToShipId; // Peer a.k.a. Server to Clients
		ENetEvent event;
		ENetEvent serverEvent;

		char ip[20] = "127.0.0.1";
		char port[5] = "5337";
	};
	static State state;
	static unsigned count = 0;

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Init() {
		state.latestShipInput.resize(10);
		state.snapshots.resize(128);
		for (auto& shipSnapshots : state.snapshots) {
			shipSnapshots.resize(10);
		}

		if (enet_initialize() != 0) {
			printf("Error when initalizing ENet\n");
			exit(EXIT_FAILURE);
		}
		atexit(enet_deinitialize);
	}

	bool& IsServer() {
		return state.IsServer;
	}

	bool IsStarted() {
		return state.IsServer ? state.server != nullptr : state.client != nullptr;
	}

	char* GetIP() {
		return state.ip;
	}

	char* GetPort() {
		return state.port;
	}

	std::vector<ShipSnapshot>& GetCurrentSnapshot() {
		return state.snapshots[state.snapshotIndex];
	}

	const unsigned GetTPS() {
		return state.tps;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ServerReceive() {
		while (enet_host_service(state.server, &state.serverEvent, 0) > 0) {
			switch (state.serverEvent.type) {
			case ENET_EVENT_TYPE_CONNECT:
				// A new client has connected and wants to know which ship he is and what position.
				// Then send all other ships to new connected ship
				// Send new ship id to client
				auto id = Game::ShipManager::CreateShip();
				{
				Protocol::JoinData joinData = {(uint32)id};
				auto joinMessage = CreateMessage(joinData, Protocol::Join);
				auto joinPacket = CreateENetPacket(joinMessage);
				state.peerToShipId[state.serverEvent.peer] = id;
				enet_peer_send(state.serverEvent.peer, 0, joinPacket);
				}
				// Send all ship postions to new client
				for (const auto& ship : Game::ShipManager::GetAllSpaceShips()) {
					if (!ship.active || ship.id == id) continue;
					Protocol::SpawnPlayerData SPD = {(uint32)id, ship.position, {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
					auto message = CreateMessage(SPD, Protocol::SpawnPlayer);
					auto packet = CreateENetPacket(message);
					enet_peer_send(state.serverEvent.peer, 0, packet);
				}
				// Send new client to all clients
				{
				auto& ship = Game::ShipManager::GetSpaceShip(id);
				Protocol::SpawnPlayerData SPD = {(uint32)id, ship.position, {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
				auto message = CreateMessage(SPD, Protocol::SpawnPlayer);
				auto packet = CreateENetPacket(message);
				enet_host_broadcast(state.server, 0, packet);
				}
				break;
			case ENET_EVENT_TYPE_DISCONNECT:
				// A Client has disconnected remove his ship
				Game::ShipManager::DestroyShip(state.peerToShipId[state.serverEvent.peer]);
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				// A packet has come interpret it correctly
				auto message = DecodeMessage(state.serverEvent.packet);
				switch (message.type) {
				case Protocol::Join:
					break;
				case Protocol::ClientInput:
					ServerInputReceive(message);
					break;
				}

				enet_packet_destroy(state.serverEvent.packet);
				break;
			}
		}
	}

	void ClientReceive() {
		while(state.client != nullptr && enet_host_service(state.client, &state.event, 0) > 0) {
			switch (state.event.type) {
			case ENET_EVENT_TYPE_RECEIVE:
				auto message = DecodeMessage(state.event.packet);
				switch (message.type) {
				case Protocol::Join:
					{
					auto joinData = (Protocol::JoinData*)message.data;
					Game::ShipManager::CreateShip((Game::SpaceId)joinData->id);
					Game::ShipManager::SetShipForClientInput(joinData->id);
					}
					break;
				case Protocol::Position:
					ClientPositionReceive(message);
					break;
				case Protocol::SpawnPlayer:
					ClientReSpawnReceive(message);
					break;
				}

				enet_packet_destroy(state.event.packet);
				break;
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartServer() {
		Game::ShipManager::Reset();
		printf("%s: Starting\n", "Server");

		//enet_address_set_host(&state.address, "127.0.0.1");
		state.address.host = ENET_HOST_ANY;
		state.address.port = std::atoi(state.port);
		
		state.server = enet_host_create(&state.address, 5, 1, 0, 0);

		if (state.server == NULL) {
			printf("Error when creating ENet server\n");
			exit(EXIT_FAILURE);
		}
		
		state.t = std::thread(ServerUpdate);

		printf("%s: Started\n", "Server");

		StartClient();
		Connect();
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopServer() {
		if (state.server == nullptr) return;
		enet_host_destroy(state.server);
		state.server = nullptr;
		state.t.join();
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartClient() {
		printf("%s: Starting\n", "Client");

		state.client = enet_host_create(NULL, 1, 1, 0, 0);

		if (state.client == NULL) {
			printf("Error when creating ENet client\n");
			exit(EXIT_FAILURE);
		}

		printf("%s: Started\n", "Client");
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopClient() {
		if (state.client == nullptr) return;
		enet_host_destroy(state.client);
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Connect() {
		printf("%s: Connecting...\n", "Client");

		enet_address_set_host(&state.address, state.ip);
		state.address.port = std::atoi(state.port);

		state.peer = enet_host_connect(state.client, &state.address, 1, 0);

		if (state.peer == NULL) {
			printf("Error when connecting\n");
			exit(EXIT_FAILURE);
		}

		if (enet_host_service(state.client, &state.event, 5000) > 0 && state.event.type == ENET_EVENT_TYPE_CONNECT) {
			printf("%s: Connection succeeded\n", "Client");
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

		while(enet_host_service(state.client, &state.event, 3000) > 0) {
			switch (state.event.type) {
			case ENET_EVENT_TYPE_DISCONNECT:
				printf("%s: Disconnected", "Client");
				Game::ShipManager::Reset();
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				enet_packet_destroy(state.event.packet);
				break;
			}
		}
	}

	void ClientUpdate(double dt) {
		// Dont do this if no client or peer
		if (state.client == nullptr || state.peer == nullptr) return;

		// This runs as fast as possible in the main game loop
		// receive positions from server save in some way only the latest are saved 

		// Save device inputs and create packet to send
		ClientReceive();

		ClientInputCapture();
	}

	void ClientInputCapture() {
		Input::Keyboard* kbd = Input::GetDefaultKeyboard();
		Protocol::ClientInputData CID = {
			(uint32)Game::ShipManager::GetShipIndexForClientInput(),
			kbd->held[Input::Key::W],
			kbd->held[Input::Key::Shift],
			kbd->held[Input::Key::Right],
			kbd->held[Input::Key::Left],
			kbd->held[Input::Key::A],
			kbd->held[Input::Key::D],
			kbd->held[Input::Key::Down],
			kbd->held[Input::Key::Up],
			kbd->pressed[Input::Key::Space]
		};

		auto msg =  Net::CreateMessage(CID, Protocol::ClientInput);
		auto packet = Net::CreateENetPacket(msg);
		msg.timeStamp = state.snapshotIndex;

		if (enet_peer_send(state.peer, 0, packet) > 0) {
			enet_packet_destroy(packet);
		}
	}

	void ClientPositionReceive(Protocol::Message& msg) {
		auto PD = (Protocol::PositionData*)msg.data;
		auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)PD->id);
		ship.position = PD->Position;
		ship.linearVelocity = PD->Velocity;
		ship.orientation = glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z);
	}

	void ClientReSpawnReceive(Protocol::Message& msg) {
		auto SPD = (Protocol::SpawnPlayerData*)msg.data;
		auto& ship = Game::ShipManager::CreateShip((Game::SpaceId)SPD->id);
		ship.position = SPD->Position;
		ship.orientation = glm::quat(SPD->Rotation.w, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z);
		ship.linearVelocity = {0,0,0};
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	// Add a new player to the world and send id and position of all ships
	//void NewPlayerConnect() {
	//	Game::SpaceId id = Game::ShipManager::CreateShip();
	//	printf("%s: NewPlayerConnect | id: %d\n", state.IsServer ? "Server" : "Client", (uint32)id);
	//	auto quat = Game::ShipManager::GetSpaceShip(id).orientation;
	//	Protocol::SpawnPlayerData SPD = {(uint)id,
	//									 Game::ShipManager::GetSpaceShip(id).position,
	//									 {quat.x, quat.y, quat.z, quat.w}
	//	};
	//	Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
	//	auto packet = CreateENetPacket(message);
	//	// Sends the packet to the new player
	//	enet_peer_send(state.peer, 0, packet);
	//	// Sends new ship to all other clients
	//	for (const auto & pair : state.peerToShipId) {
	//		enet_peer_send(pair.first, 0, packet);
	//	}
	//	enet_host_flush(state.host);
	//	// Add new player to map
	//	state.peerToShipId[state.peer] = id;
	//	for (auto & ship : Game::ShipManager::GetAllSpaceShips()) {
	//		// Same as new player ship dont send again
	//		if (ship.id == id || !ship.active) continue;
	//		auto quat = Game::ShipManager::GetSpaceShip(ship.id).orientation;
	//		Protocol::SpawnPlayerData SPD = {(uint)ship.id,
	//										 Game::ShipManager::GetSpaceShip(ship.id).position,
	//										 {quat.x, quat.y, quat.z, quat.w}
	//		};
	//		Protocol::Message message = CreateMessage(SPD, Protocol::SpawnPlayer);
	//		auto packet = CreateENetPacket(message);
	//		// Sends all other ships to the new player
	//		enet_peer_send(state.peer, 0, packet);
	//		enet_host_flush(state.host);
	//	}
	//	state.peer = NULL;
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void ClientInputRecieve(Protocol::Message& msg) {
	//	Protocol::ClientInputData* CID = (Protocol::ClientInputData*)msg.data;
	//	auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)CID->id);
	//	printf("%s: Input From Client | \n", state.IsServer ? "Server" : "Client");
	//	ship.forward = CID->Forward;
	//	ship.roll = CID->RollRight - CID->RollLeft;
	//	ship.yaw = CID->Right - CID->Left;
	//	ship.pitch = CID->PitchUp - CID->PitchDown;
	//	ship.shoot = CID->Shoot;
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void RecievePacket() {		
	//	auto message = DecodeMessage(state.event.packet);
	//	switch (message.type) {
	//	case Protocol::Join:
	//		break;
	//	case Protocol::Disconnect:
	//		break;
	//	case Protocol::ClientInput:
	//		ClientInputRecieve(message);
	//		break;
	//	case Protocol::Position:
	//		PositionMessageRecieve(message);
	//		break;
	//	case Protocol::PlayerState:
	//		break;
	//	case Protocol::SpawnPlayer:
	//		if (state.WaitingForOwnPositionAndId)
	//			SetupPlayer(message);
	//		else
	//			RespawnMessageRecieve(message); // Not Work yet
	//		break;
	//	case Protocol::SpawnAsteroid:
	//		break;
	//	case Protocol::StartGame:
	//		break;
	//	default:
	//		break;
	//	}
	//}



	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void Recieve(double dt) {
	//	if (state.host == NULL) return;
	//	// Recieves packets / messages
	//	while (enet_host_service(state.host, &state.event, 0) > 0)
	//	{
	//		switch (state.event.type)
	//		{
	//		case ENET_EVENT_TYPE_CONNECT:
	//			printf ("%s: A new client connected.\n", state.IsServer ? "Server" : "Client");
	//			state.peer = state.event.peer;
	//			NewPlayerConnect();
	//			break;
	//		case ENET_EVENT_TYPE_RECEIVE:
	//			RecievePacket();
	//			/* Clean up the packet now that we're done using it. */
	//			enet_packet_destroy (state.event.packet);
	//			break;
	//		case ENET_EVENT_TYPE_DISCONNECT:
	//			printf ("%s: disconnected.\n", state.IsServer ? "Server" : "Client");
	//			Game::ShipManager::DestroyShip(state.peerToShipId[state.event.peer]);
	//		}
	//	}
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void Send() {
	//	count++;
	//	if (state.host == NULL) return;
	//	// Sends packets server
	//	if (count % 1 == 0 && state.IsServer) {
	//		// Sends all ships pos to all clients
	//		for (const auto& ship : Game::ShipManager::GetAllSpaceShips()) {
	//			if (!ship.active) continue;
	//			Protocol::PositionData PD = {(uint32)ship.id,
	//										 ship.position,
	//										 ship.linearVelocity,
	//										 {0.0f,0.0f,0.0f},
	//										 {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
	//			auto msg =  Net::CreateMessage(PD, Protocol::Position);
	//			auto packet = Net::CreateENetPacket(msg);
	//			enet_host_broadcast(state.host, 0, packet);
	//		}
	//	}
	//	// ------------------
	//	if (count % 50 == 0 && !state.IsServer) {
	//		// sends ship input to server
	//		const auto& ship = Game::ShipManager::GetAllSpaceShips()[Game::ShipManager::GetShipIndexForClientInput()];
	//		Protocol::ClientInputData CID = {
	//			(uint32)ship.id,
	//			ship.forward > 0,
	//			ship.yaw < 0,
	//			ship.yaw > 0,
	//			ship.roll < 0,
	//			ship.roll > 0,
	//			ship.pitch > 0,
	//			ship.pitch < 0,
	//			ship.shoot
	//		};
	//		auto msg =  Net::CreateMessage(CID, Protocol::ClientInput);
	//		auto packet = Net::CreateENetPacket(msg);
	//		enet_host_broadcast(state.host, 0, packet);
	//		
	//	} 
	//	enet_host_flush(state.host);
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void SetupPlayer(Protocol::Message& msg) {
	//	state.WaitingForOwnPositionAndId = false;
	//	printf("%s: SetupPlayer\n", state.IsServer ? "Server" : "Client");
	//	Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;
	//	printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", SPD->id, SPD->Position.x, SPD->Position.y, SPD->Position.z, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z, SPD->Rotation.w);
	//	Game::SpaceId IdFromServer = (Game::SpaceId)SPD->id;
	//	Game::SpaceId NewId;
	//	while (1) {
	//		NewId = Game::ShipManager::CreateShip();
	//		if (NewId == IdFromServer) {
	//			Game::ShipManager::SetShipForClientInput((uint32)NewId);
	//			auto& ship = Game::ShipManager::GetSpaceShip(NewId);
	//			ship.position = SPD->Position;
	//			ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
	//			break;
	//		}
	//	}
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void RespawnMessageRecieve(Protocol::Message& msg) {
	//	printf("%s: RespawnMessageRecieve\n", state.IsServer ? "Server" : "Client");
	//	Protocol::SpawnPlayerData* SPD = (Protocol::SpawnPlayerData*)msg.data;
	//	printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", SPD->id, SPD->Position.x, SPD->Position.y, SPD->Position.z, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z, SPD->Rotation.w);
	//	if (Game::ShipManager::GetSpaceShip((Game::SpaceId)SPD->id).active) {
	//		// Place Ship at position
	//		auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)SPD->id);
	//		ship.position = SPD->Position;
	//		ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
	//	}
	//	else {
	//		// Ship dont exist/inactive add it and place it at correct position
	//		while (1) {
	//			Game::SpaceId NewId = Game::ShipManager::CreateShip();
	//			if (NewId == (Game::SpaceId)SPD->id) {
	//				auto& ship = Game::ShipManager::GetSpaceShip(NewId);
	//				ship.position = SPD->Position;
	//				ship.orientation = glm::quat({SPD->Rotation.w, SPD->Rotation.x,SPD->Rotation.y,SPD->Rotation.z});
	//				break;
	//			}
	//		}
	//	}
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	//void PositionMessageRecieve(Protocol::Message& msg) {
	//	Protocol::PositionData* PD = (Protocol::PositionData*)msg.data;
	//	// For now skip setting my own position | do deadreckoning?
	//	if (Game::ShipManager::GetShipIndexForClientInput() != ((Game::SpaceId)PD->id).index) {
	//		//printf("%s: id %d | pos %f %f %f | quat %f %f %f %f\n", state.IsServer ? "Server" : "Client", PD->id, PD->Position.x, PD->Position.y, PD->Position.z, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z, PD->Rotation.w);
	//		auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)PD->id);
	//		ship.position = PD->Position;
	//		ship.orientation = glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z);
	//	}
	//	else { // Clients Ship
	//		auto& ship = Game::ShipManager::GetAllSpaceShips()[Game::ShipManager::GetShipIndexForClientInput()];
	//		ship.position = glm::mix(ship.position, PD->Position, 0.01f);
	//		ship.orientation = glm::lerp(ship.orientation, glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z), 0.01f);
	//	}
	//}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ServerUpdate() {
		// Setup an empty world
		// I guess copies of asteroids but only the physics is needed
		// Then I guess I dont really need copies here becuase we already have them in memory from the client
		// and the asteroids dont move so i can just use the physics and it should just work.
		// problem with ships becuase the server computer will have both the clients states and the server states of the ship collider. Should I just move them to the correct position in the start of the each of their updates but then "races" might happen.
		// Need "special" ship colliders for the server. choose a mask for the server colliders i guess.
		// The server should check if ships are in asteroids or shot by bullets, thats all. So a server collider for ships and server bullets is needed but the asteroid can stay as they are.
		// Because this client is so close to the server there should essentially be no delay and therefore i can use the same colliders for the server and client no duplicates needed. test this first
		// For now just make the server and client then you will see if the client who has the server comes across problems then create either copies of the ships for the server or/and server functions for the updates

		// Allships

		double acumulator = 0.0;
		double timeStep = 1.0/64.0; // 64 updates per second
		double dt;
		double t = 0.0;
		unsigned numtick = 0;
		while (state.server != NULL) { // Server Gameloop
			auto start = std::chrono::steady_clock::now();

			if(acumulator >= timeStep) {
				acumulator -= timeStep;
				// Reset snapshot
				for (auto & snapshot : state.snapshots[state.snapshotIndex]) {
					snapshot.respawned = false;
					snapshot.shotABullet = false;
				}

				//ReceivePackets
				ServerReceive();

				//CheckCollisions of all ships and send states to clients | only state is respawn. save current in the snapshot and the new position
				Game::ShipManager::CheckCollisions(state.snapshots[state.snapshotIndex]);

				//UpdateShipsIndividually from the input from packets
				Game::ShipManager::Update(timeStep, state.latestShipInput, state.snapshots[state.snapshotIndex]);

				//Take Snapshot
				ServerTakeSnapshot();

				//increment snapshot index
				state.snapshotIndex = ++state.snapshotIndex % 128;
				numtick++;
			}
			std::this_thread::sleep_for(std::chrono::nanoseconds(1));

			auto end = std::chrono::steady_clock::now();
			dt = std::chrono::duration<double>(end - start).count();
			acumulator += dt;
			t += dt;
			
			state.tps = (unsigned)(numtick / t);
			if (t > 1)
			{
				t = 0;
				numtick = 0;
			}
		}
	}

	void ServerInputReceive(Protocol::Message& msg) {
		Protocol::ClientInputData* CID = (Protocol::ClientInputData*)msg.data;
		// Todo check to see that this message is newer than the last one for this ship
		ShipInput SI = {
			msg.timeStamp,
			CID->Forward,
			CID->Boost,
			CID->Left,
			CID->Right,
			CID->RollLeft,
			CID->RollRight,
			CID->PitchUp,
			CID->PitchDown,
			CID->Shoot
		};
		//printf_s("Server: Forward:%d, Boost:%d, Left:%d, Right:%d \n", SI.Forward, SI.Boost, SI.Left, SI.Right);
		state.latestShipInput[((Game::SpaceId)CID->id).index] = SI;
	}

	void ServerTakeSnapshot() {
		// Takes the snapshot of all active ships
		for (const auto & ship : Game::ShipManager::GetAllSpaceShips()) {
			if (!ship.active) continue;

			state.snapshots[state.snapshotIndex][ship.id.index].position = ship.position;
			state.snapshots[state.snapshotIndex][ship.id.index].linearVelocity = ship.linearVelocity;
			state.snapshots[state.snapshotIndex][ship.id.index].orientation = ship.orientation;
		}


		// Sends the snapshot to all clients
		for (const auto & ship : Game::ShipManager::GetAllSpaceShips()) {
			if (!ship.active) continue;

			
			if (state.snapshots[state.snapshotIndex][ship.id.index].respawned) { 
				// Sends respawn message.
				glm::quat quat = state.snapshots[state.snapshotIndex][ship.id.index].orientation;
				Protocol::SpawnPlayerData SPD = {
					(uint32)ship.id,
					state.snapshots[state.snapshotIndex][ship.id.index].position,
					{quat.x, quat.y, quat.z, quat.w}
				};
				auto message = CreateMessage(SPD, Protocol::SpawnPlayer);
				auto packet = CreateENetPacket(message);
				enet_host_broadcast(state.server, 0, packet);
			}
			else {
				// Sends positions data.
				glm::quat quat = state.snapshots[state.snapshotIndex][ship.id.index].orientation;
				Protocol::PositionData PD = {
					(uint32)ship.id,
					state.snapshots[state.snapshotIndex][ship.id.index].position,
					state.snapshots[state.snapshotIndex][ship.id.index].linearVelocity,
					{0.0f,0.0f,0.0f},
					{quat.x, quat.y, quat.z, quat.w}
				};
				auto message = CreateMessage(PD, Protocol::Position);
				auto packet = CreateENetPacket(message);
				enet_host_broadcast(state.server, 0, packet);
			}
		}
		enet_host_flush(state.server);
	}
}
