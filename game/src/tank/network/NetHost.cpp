// NetHost.cpp

#include "stdafx.h"
#include "NetHost.h"
#include "Peer.h"

#include "core/debug.h"
#include "core/Application.h"

static int s_enetUsers = 0;

// --fakeloss <percent>: drops that share of the received datagrams (a test aid)
static int ENET_CALLBACK FakeLoss(ENetHost *host, ENetEvent *event)
{
	return rand() % 100 < g_cmdline.fakeLoss ? 1 : 0;
}

NetHost::NetHost(unsigned short port, size_t maxPeers)
  : _host(NULL)
  , _event(WSA_INVALID_EVENT)
  , _registered(false)
{
	if( 0 == s_enetUsers++ && enet_initialize() )
	{
		--s_enetUsers;
		throw std::runtime_error("enet_initialize failed");
	}

	ENetAddress address;
	address.host = ENET_HOST_ANY;
	address.port = port;
	_host = enet_host_create(port ? &address : NULL, maxPeers, CHANNEL_COUNT, 0, 0);
	if( !_host )
	{
		if( 0 == --s_enetUsers )
			enet_deinitialize();
		throw std::runtime_error(port ? "could not open the UDP port" : "could not create a network host");
	}
	if( g_cmdline.fakeLoss > 0 )
		_host->intercept = FakeLoss;

	// wake the main loop as soon as a datagram arrives
	_event = WSACreateEvent();
	if( WSA_INVALID_EVENT != _event && 0 == WSAEventSelect(_host->socket, _event, FD_READ) )
	{
		g_app->RegisterHandle(_event, CreateDelegate(&NetHost::Service, this));
		_registered = true;
	}
}

NetHost::~NetHost()
{
	ShutDown();
	enet_host_destroy(_host);
	if( WSA_INVALID_EVENT != _event )
		WSACloseEvent(_event);
	if( 0 == --s_enetUsers )
		enet_deinitialize();
}

void NetHost::ShutDown()
{
	if( _registered )
	{
		g_app->UnregisterHandle(_event);
		_registered = false;
	}
	for( size_t i = 0; i < _host->peerCount; ++i )
	{
		ENetPeer *peer = &_host->peers[i];
		if( ENET_PEER_STATE_DISCONNECTED != peer->state )
		{
			peer->data = NULL;
			enet_peer_disconnect_now(peer, 0);
		}
	}
	enet_host_flush(_host);
}

ENetPeer* NetHost::Connect(const ENetAddress &address)
{
	return enet_host_connect(_host, &address, CHANNEL_COUNT, 0);
}

void NetHost::Service()
{
	if( WSA_INVALID_EVENT != _event )
		WSAResetEvent(_event);

	ENetEvent ev;
	while( enet_host_service(_host, &ev, 0) > 0 )
	{
		switch( ev.type )
		{
		case ENET_EVENT_TYPE_CONNECT:
			// ENet thins out unreliable packets when the ping grows; here they are the cure for losses.
			// Only after the handshake: it checks that these settings did not change meanwhile.
			ev.peer->packetThrottleDeceleration = 0;
			ev.peer->packetThrottle = ENET_PEER_PACKET_THROTTLE_SCALE;
			// UDP has no sign of a closed connection: a killed game is noticed only when its packets stop
			// (ENet waits up to 30 s by default, the lockstep game would stand still all that time)
			enet_peer_timeout(ev.peer, 0, 3000, 5000);
			if( !ev.peer->data && eventConnect )
				INVOKE(eventConnect) (ev.peer);
			break;
		case ENET_EVENT_TYPE_RECEIVE:
			if( Peer *p = (Peer *) ev.peer->data )
			{
				SafePtr<Peer> holder(p); // a handler may release the last reference
				p->OnReceive(ev.packet->data, ev.packet->dataLength, ev.channelID);
			}
			enet_packet_destroy(ev.packet);
			break;
		case ENET_EVENT_TYPE_DISCONNECT:
			if( Peer *p = (Peer *) ev.peer->data )
			{
				SafePtr<Peer> holder(p);
				ev.peer->data = NULL;
				p->OnDisconnected();
			}
			break;
		default:
			break;
		}
	}
}

// end of file
