// NetHost.h
// The UDP transport (ENet): one host per role (the server, every client). Packets are dispatched
// to the Peer objects as soon as they arrive: the socket is registered with the main loop.

#pragma once

#include <enet/enet.h>

class Peer;

class NetHost
{
public:
	enum { CHANNEL_RELIABLE, CHANNEL_UNRELIABLE, CHANNEL_COUNT };

	// port 0: a client host; otherwise a server listening on that UDP port
	NetHost(unsigned short port, size_t maxPeers);
	~NetHost();

	ENetPeer* Connect(const ENetAddress &address);
	void Service();          // dispatches all pending events; also drives ENet's resends and pings
	void Flush() { enet_host_flush(_host); }
	void ShutDown();         // disconnects everybody at once; nothing is dispatched any more

	Delegate<void(ENetPeer *)> eventConnect; // server: a new connection

private:
	ENetHost *_host;
	WSAEVENT  _event;
	bool      _registered;
	NetHost(const NetHost &);
	NetHost& operator = (const NetHost &);
};

// end of file
