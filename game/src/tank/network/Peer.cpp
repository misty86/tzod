// Peer.cpp

#include "stdafx.h"

#include "Peer.h"

#include "core/debug.h"

///////////////////////////////////////////////////////////////////////////////

Peer::Peer(NetHost *host, ENetPeer *peer)
  : _in(false)
  , _out(true)
  , _host(host)
  , _peer(peer)
  , _sentRecent(0)
  , _paused(false)
  , _closed(false)
  , _disconnected(false)
{
	if( _peer ) // NULL for a replay: the data comes from a recording
		_peer->data = this;
}

Peer::~Peer()
{
	if( !_closed )
		Close();
}

void Peer::Close()
{
	// Close may be called from inside one of our own handlers; from now on nothing is dispatched
	if( !_closed )
	{
		_closed = true;
		if( _peer )
		{
			_peer->data = NULL;
			enet_peer_disconnect_later(_peer, 0); // after the queued messages (a reject reason)
			_host->Flush();
			_peer = NULL;
		}
		while( !_pendingCalls.empty() )
			_pendingCalls.pop();
	}
}

void Peer::Disconnect(int err)
{
	// eventDisconnect fires once; the owner usually releases the peer from it
	if( _closed || _disconnected )
		return;
	_disconnected = true;
	_pendingCalls = std::queue<PendingRemoteCall>();
	assert(eventDisconnect);
	INVOKE(eventDisconnect) (this, err);
}

void Peer::OnDisconnected()
{
	_peer = NULL; // ENet has released it
	TRACE("peer: disconnected");
	Disconnect(0);
}

void Peer::Post(int func, const Variant &arg)
{
	if( _closed || _disconnected || !_peer )
		return;

	_out.EntityBegin();
	_out & func;
	_out & const_cast<Variant &>(arg);
	_out.EntityEnd();

	std::vector<char> bytes;
	_out.TakeOutput(bytes);
	ENetPacket *packet = enet_packet_create(&bytes[0], bytes.size(), ENET_PACKET_FLAG_RELIABLE);
	if( !packet || enet_peer_send(_peer, NetHost::CHANNEL_RELIABLE, packet) )
	{
		if( packet ) enet_packet_destroy(packet);
		TRACE("peer: could not send");
		return;
	}
	_sentRecent += bytes.size();
	_host->Flush(); // at once: the lockstep waits for every message
}

void Peer::PostUnreliable(int func, const Variant &arg)
{
	if( _closed || _disconnected || !_peer )
		return;

	DataStream out(true); // its own zlib stream: any of these packets may be lost
	out.EntityBegin();
	out & func;
	out & const_cast<Variant &>(arg);
	out.EntityEnd();

	std::vector<char> bytes;
	out.TakeOutput(bytes);
	ENetPacket *packet = enet_packet_create(&bytes[0], bytes.size(), ENET_PACKET_FLAG_UNSEQUENCED);
	if( packet && enet_peer_send(_peer, NetHost::CHANNEL_UNRELIABLE, packet) )
		enet_packet_destroy(packet);
	_sentRecent += bytes.size();
	_host->Flush();
}

void Peer::RegisterHandler(int func, Variant::TypeId argType, HandlerProc handler)
{
	assert(0 == _handlers.count(func));
	_handlers[func].argType = argType;
	_handlers[func].handler = handler;
}

void Peer::OnReceive(const void *data, size_t size, int channel)
{
	if( _closed || _disconnected )
		return;

	if( NetHost::CHANNEL_UNRELIABLE == channel )
	{
		// one self-contained message, handled at once (it carries its own sequence numbers)
		DataStream in(false);
		in.Feed(data, size);
		if( !in.EntityProbe() )
			return;
		in.EntityBegin();
		int func = -1;
		in & func;
		HandlersMap::const_iterator it = _handlers.find(func);
		if( _handlers.end() == it || in.HasError() )
			return; // garbage in an unreliable packet is just dropped
		Variant arg;
		arg.ChangeType(it->second.argType);
		in & arg;
		in.EntityEnd();
		if( !in.HasError() )
			INVOKE(it->second.handler) (this, -1, arg);
		return;
	}

	if( onReliableData )
		onReliableData(data, size);
	_in.Feed(data, size);
	while( !_closed && !_disconnected && _in.EntityProbe() )
	{
		_in.EntityBegin();
		int func = -1;
		_in & func;
		HandlersMap::const_iterator it = _handlers.find(func);
		if( _handlers.end() == it || _in.HasError() )
		{
			TRACE("peer: invalid function code %d", func);
			Disconnect(-1);
			return;
		}
		PendingRemoteCall pc;
		pc.handler = it->second.handler;
		pc.arg.ChangeType(it->second.argType);
		_in & pc.arg;
		_in.EntityEnd();
		if( _in.HasError() )
		{
			TRACE("peer: malformed data received");
			Disconnect(-1);
			return;
		}
		_pendingCalls.push(pc);
	}
	if( _in.HasError() )
	{
		TRACE("peer: malformed data received");
		Disconnect(-1);
		return;
	}

	if( !_paused )
	{
		ProcessInput();
	}
}

void Peer::ProcessInput()
{
	SafePtr<Peer> holder(this); // a handler may release the last reference to this peer
	while( !_pendingCalls.empty() && !_paused && !_closed && !_disconnected )
	{
		PendingRemoteCall pc(_pendingCalls.front());
		_pendingCalls.pop();

		INVOKE(pc.handler) (this, -1, pc.arg);
	}
}

void Peer::Pause()
{
	assert(!_paused);
	_paused = true;
}

void Peer::Resume()
{
	if( _paused )
	{
		_paused = false;
		ProcessInput();
	}
}

// end of file
