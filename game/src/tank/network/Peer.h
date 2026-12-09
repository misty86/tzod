// Peer.h

#pragma once

#include "Variant.h"
#include "NetHost.h"

///////////////////////////////////////////////////////////////////////////////

// A connection over ENet. Post() is reliable and ordered (one zlib stream per direction, like the
// TCP version); PostUnreliable() may be lost or arrive out of order and bypasses Pause().
class Peer : public RefCounted
{
public:
	Peer(NetHost *host, ENetPeer *peer);
	virtual ~Peer();

	void Close();
	Delegate<void(Peer *, int errorCode)> eventDisconnect;

	size_t GetSentRecent() { size_t tmp = _sentRecent; _sentRecent = 0; return tmp; }
	size_t GetPending() const { return _pendingCalls.size(); }
	size_t GetTrafficIn() const { return _in.GetTraffic(); }
	size_t GetTrafficOut() const { return _out.GetTraffic(); }
	unsigned int GetRoundTripTime() const { return _peer ? _peer->roundTripTime : 0; }

	void Post(int func, const Variant &arg);
	void PostUnreliable(int func, const Variant &arg);

	typedef Delegate<void(Peer *from, int taskId, const Variant &arg)> HandlerProc;
	void RegisterHandler(int func, Variant::TypeId argType, HandlerProc handler);

	void Pause();
	void Resume();

	bool IsClosed() const { return _closed || _disconnected; }

	// the reliable stream as it comes, before it is parsed (TankClient records it for replays)
	std::function<void(const void *data, size_t size)> onReliableData;

	// NetHost; a replay feeds the recorded reliable stream here too
	void OnReceive(const void *data, size_t size, int channel);
	void OnDisconnected();

private:
	void ProcessInput();
	void Disconnect(int err);

	NetHost  *_host;
	ENetPeer *_peer;

	DataStream _in;
	DataStream _out;

	struct RemoteFunction
	{
		Variant::TypeId argType;
		HandlerProc handler;
	};

	typedef std::map<int, RemoteFunction> HandlersMap;
	HandlersMap _handlers;

	struct PendingRemoteCall
	{
		HandlerProc handler;
		Variant arg;
	};
	std::queue<PendingRemoteCall> _pendingCalls;

	size_t _sentRecent;
	bool _paused;
	bool _closed;        // Close() was called; nothing is sent or dispatched any more
	bool _disconnected;  // eventDisconnect has fired
};

// end of file
