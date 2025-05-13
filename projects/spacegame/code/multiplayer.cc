#include "config.h"
#include "multiplayer.h"
#include <thread>
#include <unordered_map>

#include "spaceship.h"
#include "enet/enet.h"
#include "render/input/inputserver.h"
#include "render/input/keyboard.h"

namespace Net {

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	// Not complete
	ENetPacket* CreateENetPacket(const Protocol::Message& msg, uint32 enet_flag = ENET_PACKET_FLAG_UNSEQUENCED) {
		unsigned int size = 0;
		switch (msg.type) {
		case Protocol::Join:
			size = sizeof(Protocol::JoinData);
			break;
		case Protocol::Disconnect:
			size = sizeof(Protocol::DisconnectData);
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
		case Protocol::SpawnProjectile:
			size = sizeof(Protocol::SpawnProjectileData);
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
	Protocol::Message CreateMessage(T& messageData, unsigned timeStamp, Protocol::MessageType type) {
		Protocol::Message msg;
		msg.type = type;
		msg.timeStamp = timeStamp;
		msg.data = (void*)&messageData;
		return msg;
	}
	// Makes the packet to a message but does not check that the data pointer is correct | data is removed when destroy packet is called.
	Protocol::Message DecodeMessage(ENetPacket* packet) {
		Protocol::Message msg;
		msg.type = ((Protocol::Message*)packet->data)->type;
        msg.timeStamp = ((Protocol::Message*)packet->data)->timeStamp;
		msg.data = ((Protocol::Message*)packet->data)+1;
		return msg;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/
	struct Client {
		unsigned timeStamp = 0;
		unsigned snapshotIndex = 0;
		std::vector<std::vector<ShipSnapshot>> snapshots; // Taken at fixed intervals on both client and server
		std::vector<ShipState> latestReceivedPositions;


		ENetHost* host = NULL; // Local Client
		ENetPeer* peer = NULL; // Peer a.k.a. Client to Server
		ENetAddress address;
		ENetEvent event;

		char ip[20] = "127.0.0.1";
		char port[5] = "5337";

		double accumulator = 0.0;
	};

	struct Server {
		unsigned timeStamp = 0;
		unsigned snapshotIndex = 0;
		std::vector<std::vector<ShipSnapshot>> snapshots; // Taken at fixed intervals on both client and server


		std::vector<ShipInput> latestShipInput; // For Server

		ENetHost* host = NULL; // Local Server
		std::unordered_map<ENetPeer*, Game::SpaceId> peerToShipId; // Peer a.k.a. Server to Clients
		ENetAddress address;
		ENetEvent event;

		char port[5] = "5337";

		std::thread t;
	};

	static Client client;
	static Server server;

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

	bool IsStarted() {
		return (client.host != nullptr || server.host != nullptr);
	}

	bool IsServer() {
		return server.host != nullptr;
	}

	char* GetClientIP() {
		return client.ip;
	}

	char* GetClientPort() {
		return client.port;
	}

	char* GetServerPort() {
		return server.port;
	}

	std::vector<ShipSnapshot>& GetServerCurrentSnapshot() {
		return server.snapshots[server.snapshotIndex];
	}

	std::vector<ShipSnapshot>& GetClientCurrentSnapshot() {
		return client.snapshots[client.snapshotIndex];
	}

	std::vector<ShipSnapshot>& GetClientPreviousSnapshot() {
		return client.snapshots[(client.snapshotIndex + 127)%128];
	}

	std::vector<std::vector<ShipSnapshot>>& GetClientSnapshot()	{
		return client.snapshots;
	}

	std::vector<ShipState>& GetLatestPositions() {
		return client.latestReceivedPositions;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ServerReceive(std::pair<unsigned, bool>* wantShoot, Game::World& world) {
		// Set Time for want shoot
		for (int i = 0; i < 10; i++) {
			if (wantShoot[i].second) {
				wantShoot[i].first = server.timeStamp;
				wantShoot[i].second = false;
			}
		}
		while (enet_host_service(server.host, &server.event, 0) > 0) {
			switch (server.event.type) {
			case ENET_EVENT_TYPE_CONNECT:
				// A new client has connected and wants to know which ship he is and what position.
				// Then send all other ships to new connected ship
				// Send new ship id to client
				auto id = Game::ShipManager::CreateShip(world);
				{
					Protocol::JoinData joinData = {id.index};
					auto joinMessage = CreateMessage(joinData, server.timeStamp, Protocol::Join);
					auto joinPacket = CreateENetPacket(joinMessage, ENET_PACKET_FLAG_RELIABLE);
					server.peerToShipId[server.event.peer] = id;
					enet_peer_send(server.event.peer, 0, joinPacket);
				}

				// Send all ship postions to new client
				for (const auto& ship : Game::ShipManager::GetAllSpaceShips()) {
					if (!ship.active || ship.id == id) continue;
					Protocol::SpawnPlayerData SPD = {ship.id.index, ship.position, {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
					auto message = CreateMessage(SPD, server.timeStamp, Protocol::SpawnPlayer);
					auto packet = CreateENetPacket(message, ENET_PACKET_FLAG_RELIABLE);
					enet_peer_send(server.event.peer, 0, packet);
				}

				// Send new client to all clients
				{
					auto& ship = Game::ShipManager::GetSpaceShip(id);
					Protocol::SpawnPlayerData SPD = {id.index, ship.position, {ship.orientation.x, ship.orientation.y, ship.orientation.z, ship.orientation.w}};
					auto message = CreateMessage(SPD, server.timeStamp, Protocol::SpawnPlayer);
					auto packet = CreateENetPacket(message, ENET_PACKET_FLAG_RELIABLE);
					enet_host_broadcast(server.host, 0, packet);
				}

				printf("Server: Client connected\n");
				break;
			case ENET_EVENT_TYPE_DISCONNECT:
				// A Client has disconnected remove his ship
				// TODO Send disconnect message to all clients so they know that a ship has disconnected.
				{
					Protocol::DisconnectData Dis = {server.peerToShipId[server.event.peer].index};
					auto msg = CreateMessage(Dis, server.timeStamp, Protocol::Disconnect);
					auto packet = CreateENetPacket(msg, ENET_PACKET_FLAG_RELIABLE);
					enet_host_broadcast(server.host, 0, packet);
				}
				Game::ShipManager::DestroyShip(server.peerToShipId[server.event.peer]);
				printf("Server: Client disconnected\n");
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				// A packet has come interpret it correctly
				auto message = DecodeMessage(server.event.packet);
				switch (message.type) {
				case Protocol::Join:
					break;
				case Protocol::ClientInput:
					ServerInputReceive(message, wantShoot);
					break;
				}
				enet_packet_destroy(server.event.packet);
				break;
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ClientReceive() {
		while(client.host != nullptr && enet_host_service(client.host, &client.event, 0) > 0) {
			switch (client.event.type) {
			case ENET_EVENT_TYPE_RECEIVE:
				auto message = DecodeMessage(client.event.packet);
				switch (message.type) {
				case Protocol::Join:
					{
					auto joinData = (Protocol::JoinData*)message.data;
					Game::ShipManager::CreateShip(Game::ShipManager::Instance(), (Game::SpaceId)joinData->id);
					Game::ShipManager::SetShipForClientInput(joinData->id);
					}
					break;
				case Protocol::Disconnect:
					{
					auto disData = (Protocol::DisconnectData*)message.data;
					Game::ShipManager::DestroyShip((Game::SpaceId)disData->id);
					}
					break;
				case Protocol::Position:
					ClientPositionReceive(message);
					break;
				case Protocol::SpawnPlayer:
					ClientReSpawnReceive(message);
					break;
				case Protocol::SpawnProjectile:
					ClientSpawnProjectileReceive(message);
					break;
				}

				enet_packet_destroy(client.event.packet);
				break;
			}
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartServer() {
		printf("%s: Starting\n", "Server");
		Game::ShipManager::Reset();

		server.latestShipInput.resize(10);
		server.snapshots.resize(128);
		for (auto& shipSnapshots : server.snapshots) {
			shipSnapshots.resize(10);
		}

		server.address.host = ENET_HOST_ANY;
		server.address.port = std::atoi(server.port);
		
		server.host = enet_host_create(&server.address, 5, 1, 0, 0);

		if (server.host == NULL) {
			printf("Error when creating ENet server\n");
			exit(EXIT_FAILURE);
		}
		
		server.t = std::thread(ServerUpdate);

		printf("%s: Started\n", "Server");

		StartClient();
		Connect();
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopServer() {
		if (server.host == nullptr) return;
		enet_host_destroy(server.host);
		server.host = nullptr;
		server.t.join();
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StartClient() {
		printf("%s: Starting\n", "Client");

		client.snapshots.resize(128);
		for (auto& shipSnapshots : client.snapshots) {
			shipSnapshots.resize(10);
		}
		client.latestReceivedPositions.resize(10);

		client.host = enet_host_create(NULL, 1, 1, 0, 0);

		if (client.host == NULL) {
			printf("Error when creating ENet client\n");
			exit(EXIT_FAILURE);
		}

		printf("%s: Started\n", "Client");
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void StopClient() {
		if (client.host == nullptr) return;
		enet_host_destroy(client.host);
		enet_peer_reset(client.peer);
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Connect() {
		printf("%s: Connecting...\n", "Client");

		enet_address_set_host(&client.address, client.ip);
		client.address.port = std::atoi(client.port);

		client.peer = enet_host_connect(client.host, &client.address, 1, 0);

		if (client.peer == NULL) {
			printf("Error when connecting\n");
			exit(EXIT_FAILURE);
		}

		if (enet_host_service(client.host, &client.event, 5000) > 0 && client.event.type == ENET_EVENT_TYPE_CONNECT) {
			printf("%s: Connection succeeded\n", "Client");
		}
		else {
			enet_peer_reset(client.peer);
			printf("Connection failed\n");
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void Disconnect() {
		enet_peer_disconnect(client.peer, 0);

		while(enet_host_service(client.host, &client.event, 3000) > 0) {
			switch (client.event.type) {
			case ENET_EVENT_TYPE_DISCONNECT:
				printf("%s: Disconnected\n", "Client");
				Game::ShipManager::Reset();
				break;
			case ENET_EVENT_TYPE_RECEIVE:
				enet_packet_destroy(client.event.packet);
				break;
			}
		}
		enet_peer_reset(client.peer);
		client.peer = nullptr;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	// This runs as fast as possible in the main game loop
	void ClientUpdate(double dt) {
		// Dont do this if no client or peer
		if (client.host == nullptr || client.peer == nullptr) return;


		// receive positions from server save in a latest received positions
		ClientReceive();

		// Save device inputs and create packet to send | Sends a packet every update
		ClientInputCapture();

		client.accumulator += dt;
		if (client.accumulator >= timeStep) {
			client.accumulator -= timeStep;
			ClientTakeSnapshot();
			client.snapshotIndex = ++client.snapshotIndex % 128;
		}
		client.timeStamp++; // Weird stuff might happen when hitting unsigned limit
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ClientInputCapture() {
		if (Game::ShipManager::GetShipIndexForClientInput() == Game::SpaceId::Invalid().index) return;
		Input::Keyboard* kbd = Input::GetDefaultKeyboard();
		Protocol::ClientInputData CID = {
			(uint32)Game::ShipManager::GetShipIndexForClientInput(),
			kbd->held[Input::Key::W],
			kbd->held[Input::Key::Shift],
			kbd->held[Input::Key::Left],
			kbd->held[Input::Key::Right],
			kbd->held[Input::Key::A],
			kbd->held[Input::Key::D],
			kbd->held[Input::Key::Down],
			kbd->held[Input::Key::Up],
			kbd->held[Input::Key::Space]
		};

		auto msg =  Net::CreateMessage(CID, client.timeStamp, Protocol::ClientInput);
		auto packet = Net::CreateENetPacket(msg);

		if (enet_peer_send(client.peer, 0, packet) > 0) {
			enet_packet_destroy(packet);
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ClientPositionReceive(Protocol::Message& msg) {
		auto PD = (Protocol::PositionData*)msg.data;
		auto& ship = Game::ShipManager::GetSpaceShip((Game::SpaceId)PD->id);
		if (client.latestReceivedPositions[PD->id].timeStamp > msg.timeStamp) return;

		// Real
		client.latestReceivedPositions[PD->id].timeStamp = msg.timeStamp;
		client.latestReceivedPositions[PD->id].position = PD->Position;
		client.latestReceivedPositions[PD->id].linearVelocity = PD->Velocity;
		client.latestReceivedPositions[PD->id].orientation = glm::quat(PD->Rotation.w, PD->Rotation.x, PD->Rotation.y, PD->Rotation.z);
		client.latestReceivedPositions[PD->id].time = 0;
	}

	void ClientReSpawnReceive(Protocol::Message& msg) {
		auto SPD = (Protocol::SpawnPlayerData*)msg.data;
		auto& ship = Game::ShipManager::CreateShip(Game::ShipManager::Instance(), (Game::SpaceId)SPD->id);
		ship.position = SPD->Position;
		ship.orientation = glm::quat(SPD->Rotation.w, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z);
		ship.linearVelocity = {0,0,0};

		client.latestReceivedPositions[SPD->id].timeStamp = msg.timeStamp;
		client.latestReceivedPositions[SPD->id].respawned = true;
		client.latestReceivedPositions[SPD->id].position = SPD->Position;
		client.latestReceivedPositions[SPD->id].linearVelocity = {0,0,0};
		client.latestReceivedPositions[SPD->id].orientation = glm::quat(SPD->Rotation.w, SPD->Rotation.x, SPD->Rotation.y, SPD->Rotation.z);
		client.latestReceivedPositions[SPD->id].time = 0;
	}

	void ClientSpawnProjectileReceive(Protocol::Message& msg) {
		Protocol::SpawnProjectileData* SPD = (Protocol::SpawnProjectileData*)msg.data;
		Game::ShipManager::ShootBullet(SPD->position, SPD->direction, SPD->velocity);
	}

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

		double acumulator = 0.0; // 64 updates per second
		double t = 0.0;

		std::pair<unsigned, bool> wantShoot[10];
		wantShoot[0].first = 0;
		wantShoot[1].first = 0;
		wantShoot[2].first = 0;
		wantShoot[3].first = 0;
		wantShoot[4].first = 0;
		wantShoot[5].first = 0;
		wantShoot[6].first = 0;
		wantShoot[7].first = 0;
		wantShoot[8].first = 0;
		wantShoot[9].first = 0;

		Game::World world = Game::ShipManager::Create(1000);
		int sender = 0;
		while (server.host != NULL) { // Server Gameloop
			auto start = std::chrono::steady_clock::now();

			if(acumulator >= timeStep) {
				acumulator -= timeStep;
				sender++;
				// Reset snapshot
				for (auto & snapshot : server.snapshots[server.snapshotIndex]) {
					snapshot.respawned = false;
					snapshot.shotABullet = false;
				}

				ServerReceive(wantShoot, world);

				//CheckCollisions of all ships and send states to clients | only state is respawn. save current in the snapshot and the new position
				Game::ShipManager::CheckCollisions(world, server.snapshots[server.snapshotIndex]);

				//UpdateShipsIndividually from the input from packets
				Game::ShipManager::Update(timeStep, world, server.latestShipInput, server.snapshots[server.snapshotIndex]);

				//Take Snapshot
				ServerTakeSnapshot(world);

				//Sends packets to clients
				if (sender >= 1) {
					ServerSend(world);
					sender = 0;
				}

				//increment snapshot index
				server.snapshotIndex = ++server.snapshotIndex % 128;
				server.timeStamp++;
			}
			std::this_thread::sleep_for(std::chrono::nanoseconds(1));

			auto end = std::chrono::steady_clock::now();
			acumulator += std::chrono::duration<double>(end - start).count();
		}
	}

	void ServerSend(Game::World& world) {
		// Sends the snapshot to all clients
		for (const auto & ship : world.spaceShips) {
			if (!ship.active) continue;

			
			if (server.snapshots[server.snapshotIndex][ship.id.index].respawned) { 
				// Sends respawn message.
				glm::quat quat = server.snapshots[server.snapshotIndex][ship.id.index].orientation;
				Protocol::SpawnPlayerData SPD = {
					(uint32)ship.id,
					server.snapshots[server.snapshotIndex][ship.id.index].position,
					{quat.x, quat.y, quat.z, quat.w}
				};
				auto message = CreateMessage(SPD, server.timeStamp, Protocol::SpawnPlayer);
				auto packet = CreateENetPacket(message, ENET_PACKET_FLAG_RELIABLE);
				enet_host_broadcast(server.host, 0, packet);
				continue; // IF died skip all else for this ship
			}

			// Sends positions data.
			glm::quat quat = server.snapshots[server.snapshotIndex][ship.id.index].orientation;
			Protocol::PositionData PD = {
				(uint32)ship.id,
				server.snapshots[server.snapshotIndex][ship.id.index].position,
				server.snapshots[server.snapshotIndex][ship.id.index].linearVelocity,
				{quat.x, quat.y, quat.z, quat.w}
			};
			auto message = CreateMessage(PD, server.timeStamp, Protocol::Position);
			auto packet = CreateENetPacket(message);
			enet_host_broadcast(server.host, 0, packet);
			
			if (server.snapshots[server.snapshotIndex][ship.id.index].shotABullet) { // Sends the postion and direction of the ship that fired the bullets
				{
				glm::vec3 pos = world.projectiles[server.latestShipInput[ship.id.index].shootBulletsIndex.first].position;
				glm::vec3 dir = world.projectiles[server.latestShipInput[ship.id.index].shootBulletsIndex.first].direction;
				Protocol::SpawnProjectileData SPD = {pos, dir, 25};
				auto message = CreateMessage(SPD, server.timeStamp, Protocol::SpawnProjectile);
				auto packet = CreateENetPacket(message);
				enet_host_broadcast(server.host, 0, packet);
				}
				{
				glm::vec3 pos = world.projectiles[server.latestShipInput[ship.id.index].shootBulletsIndex.second].position;
				glm::vec3 dir = world.projectiles[server.latestShipInput[ship.id.index].shootBulletsIndex.second].direction;
				Protocol::SpawnProjectileData SPD = {pos, dir, 25};
				auto message = CreateMessage(SPD, server.timeStamp, Protocol::SpawnProjectile);
				auto packet = CreateENetPacket(message);
				enet_host_broadcast(server.host, 0, packet);
				}
			}
		}
		enet_host_flush(server.host);
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ServerInputReceive(Protocol::Message& msg, std::pair<unsigned, bool>* wantShoot) {
		Protocol::ClientInputData* CID = (Protocol::ClientInputData*)msg.data;

		// Skips old messages
		if (msg.timeStamp < server.latestShipInput[((Game::SpaceId)CID->id).index].timeStamp) return;

		if (server.latestShipInput[((Game::SpaceId)CID->id).index].Shoot || server.timeStamp - wantShoot[((Game::SpaceId)CID->id).index].first < 12) // 64 = 1.0s
			wantShoot[((Game::SpaceId)CID->id).index].second = false;
		else
			wantShoot[((Game::SpaceId)CID->id).index].second = wantShoot[((Game::SpaceId)CID->id).index].second ? true : CID->Shoot;

		ShipInput SI = {
			{0,0},
			msg.timeStamp,
			CID->Forward,
			CID->Boost,
			CID->Left,
			CID->Right,
			CID->RollLeft,
			CID->RollRight,
			CID->PitchUp,
			CID->PitchDown,
			wantShoot[((Game::SpaceId)CID->id).index].second
		};
		//printf_s("Server: Forward:%d, Boost:%d, Left:%d, Right:%d \n", SI.Forward, SI.Boost, SI.Left, SI.Right);
		server.latestShipInput[((Game::SpaceId)CID->id).index] = SI;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ServerTakeSnapshot(Game::World& world) {
		// Takes the snapshot of all active ships
		for (const auto & ship : world.spaceShips) {
			if (!ship.active) continue;
			server.snapshots[server.snapshotIndex][ship.id.index].timeStamp = server.latestShipInput[ship.id.index].timeStamp;
			server.snapshots[server.snapshotIndex][ship.id.index].position = ship.position;
			server.snapshots[server.snapshotIndex][ship.id.index].linearVelocity = ship.linearVelocity;
			server.snapshots[server.snapshotIndex][ship.id.index].orientation = ship.orientation;
		}
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/

	void ClientTakeSnapshot() {
		// Takes the snapshot of all active ships
		for (const auto & ship : Game::ShipManager::GetAllSpaceShips()) {
			if (!ship.active) continue;

			client.snapshots[server.snapshotIndex][ship.id.index].timeStamp = client.latestReceivedPositions[ship.id.index].timeStamp;
			client.snapshots[client.snapshotIndex][ship.id.index].position = ship.position;
			client.snapshots[client.snapshotIndex][ship.id.index].linearVelocity = ship.linearVelocity;
			client.snapshots[client.snapshotIndex][ship.id.index].orientation = ship.orientation;
		}
		client.snapshotIndex = ++client.snapshotIndex % 128;
	}

	/**
	* ------------------------------------------------------------------------------------------------
	*/
}
