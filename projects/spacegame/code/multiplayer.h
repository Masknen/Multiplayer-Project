#pragma once
#include <string>
#include <vector>

#include "protocol.h"
#include "spaceship.h"

namespace Game
{
	struct World;
}

namespace Net {

	const double timeStep = 1.0 / 64.0;

	struct ShipSnapshot {
		unsigned timeStamp = 0;
		bool respawned : 1 = false;
		bool shotABullet : 1 = false;
		glm::vec3 position = {INFINITY, INFINITY, INFINITY};
		glm::vec3 linearVelocity = {0.0f,0.0f,0.0f};
		glm::quat orientation = glm::identity<glm::quat>();
	};

	struct ShipState {
		unsigned serverTimeStamp = 0;
		unsigned clientTimeStamp = 0;
		bool respawned : 1 = false;
		glm::vec3 position = {INFINITY, INFINITY, INFINITY};
		glm::vec3 linearVelocity = {0.0f,0.0f,0.0f};
		glm::quat orientation = glm::identity<glm::quat>();
		float time = 0;
	};

	struct ShipInput {
		std::pair<unsigned, unsigned> shootBulletsIndex;
		unsigned timeStamp = 0;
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

	void Init();

	bool IsStarted();
	// Returns false if not started, essentially is server is started
	bool IsServer();

	char* GetClientIP();
	char* GetClientPort();

	char* GetServerPort();

	std::vector<ShipSnapshot>& GetServerCurrentSnapshot();
	std::vector<ShipSnapshot>& GetClientCurrentSnapshot();
	std::vector<ShipSnapshot>& GetClientPreviousSnapshot();
	std::vector<std::vector<ShipSnapshot>>& GetClientSnapshot();

	std::vector<ShipState>& GetLatestPositions();

	void ServerReceive(std::pair<unsigned, bool>* wantShoot, Game::World& world);

	void ClientReceive();

	void Send();

	// Server
	void StartServer();
	void StopServer();

	// Client
	void StartClient();
	void StopClient();

	// Client
	void Connect();
	void Disconnect();

	// Client
	void ClientUpdate(double dt);

	// Client
	void ClientInputCapture();

	// Client
	void ClientPositionReceive(Protocol::Message& msg);
	// Client
	void ClientReSpawnReceive(Protocol::Message& msg);
	//Client
	void ClientSpawnProjectileReceive(Protocol::Message& msg);

	// Server | runs on thread
	void ServerUpdate();

	// Server
	void ServerSend(Game::World& world);

	//Server
	void ServerInputReceive(Protocol::Message& msg, std::pair<unsigned, bool>* wantShoot);

	//Server
	void ServerTakeSnapshot(Game::World& world);

	//Client
	void ClientTakeSnapshot();

}
