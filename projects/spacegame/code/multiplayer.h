#pragma once
#include <vector>

#include "protocol.h"


namespace Net {

	struct ShipSnapshot {
		bool respawned = false;
		bool shotABullet = false;
		glm::vec3 position = {INFINITY, INFINITY, INFINITY};
		glm::vec3 linearVelocity = {0.0f,0.0f,0.0f};
		glm::quat orientation = glm::identity<glm::quat>();
	};

	struct ShipInput {
		unsigned timeStamp;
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

	bool& IsServer();

	std::vector<ShipSnapshot>& GetCurrentSnapshot();

	const unsigned GetTPS();

	void ServerReceive();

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

	// Server | runs on thread
	void ServerUpdate();

	//Server
	void ServerInputReceive(Protocol::Message& msg);

}
