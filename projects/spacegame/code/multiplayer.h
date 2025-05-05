#pragma once
#include "protocol.h"


namespace Net {

	void Init();

	bool& IsServer();

	void Recieve(double dt);

	void Send();

	// Server
	void StartServer();

	// Server
	void StopServer();

	// Server
	void NewPlayerConnect();

	// Server
	void ClientInputRecieve(Protocol::Message& msg);

	// Server/Client
	void RecievePacket();


	// Client
	void StartClient();

	// Client
	void StopClient();

	// Client
	void Connect();

	// Client
	void Disconnect();

	// Client
	void SetupPlayer(Protocol::Message& msg);

	// Client | Add a Player or Respawn a Player
	void RespawnMessageRecieve(Protocol::Message& msg);

	// Client | Set given ship at given location
	void PositionMessageRecieve(Protocol::Message& msg);



}
