#pragma once
#include "protocol.h"


namespace Net {

	void Init();

	bool& IsServer();

	void Update();
	// Server
	void StartServer();

	// Server
	void StopServer();

	// Server
	void NewPlayerConnect();

	// Server/Client
	void RecievePacket();

	// Client
	void StartClient();

	// Client
	void StopClient();

	// Client
	void Connect();

	// Client
	void SetupPlayer(Protocol::Message& msg);

	// Add a Player or Respawn a Player
	void RespawnMessageRecieve(Protocol::Message& msg);



}
