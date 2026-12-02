// TankServer.h

#pragma once

#include "Peer.h"
#include "ControlPacket.h"
#include "CommonTypes.h"

#include "core/BitCounter.h"


class PeerServer : public Peer
{
public:
	unsigned short      id;
	ControlPacket       ctrl;
	PlayerDesc          desc;
	int                 svlatency;
	BitCounter<128>     leading;
	bool                descValid;
	bool                ctrlValid;
	bool                ready;
	bool                dead;       // disconnected; removed by TankServer::Update
	bool                returning;  // takes the slot of a player who left the running game
	bool                resyncDone; // loaded the current snapshot

	PeerServer(SOCKET s_);
};

///////////////////////////////////////////////////////////////////////////////

class LobbyClient;

class TankServer
{
	GameInfo _gameInfo;

	unsigned short _nextFreeId;

	typedef std::list<SafePtr<PeerServer> >  PeerList;
	PeerList _clients;
	PeerList _dead;           // disconnected peers waiting for Update()

	typedef std::pair<int, Variant> PostType;
	std::vector<PostType> _players; // including bots

	// Players who left the running game keep their slot (and score) and may return.
	// Their slot gets an empty control packet in every frame.
	std::set<unsigned short> _absentIds;

	int _connectedCount;
	int _frameReadyCount;     // how much clients have ctrl data in buffer
	DWORD _frameWaitStart;    // when the first packet of the pending frame arrived
	bool _gameStarted;
	bool _shutDown;

	// resynchronization: while a player returns, every peer loads a snapshot of the host's level
	bool  _resync;
	int   _resyncEpoch;
	DWORD _resyncStart;
	unsigned short _returningId; // 0 if the returning player is gone

	BalanceList _balance;     // the host's values; every peer gets them on connect and before a resync

	Socket _socketListen;

	SafePtr<LobbyClient> _announcer;

#ifdef NETWORK_DEBUG
	typedef std::map<unsigned int, DWORD> FrameToCSMap;
	FrameToCSMap _frame2cs;
#endif

	void SendFrame();

	void OnListenerEvent();
	void OnDisconnect(Peer *who, int err);
	void RemoveClient(const SafePtr<PeerServer> &who);
	void Reject(PeerServer *who, const std::string &reason);
	void Kick(PeerServer *who, const char *reason);
	void CheckAllReady();
	void BeginResync(PeerServer *returning);
	void CheckResyncComplete();
	bool IsHostClient(const PeerServer *peer) const;
	const PlayerDescEx* FindPlayerInfo(unsigned short id) const;

	void BroadcastTextMessage(const std::string &msg);

	// remote functions
	void SvControl(Peer *from, int task, const Variant &arg);
	void SvTextMessage(Peer *from, int task, const Variant &arg);
	void SvPlayerReady(Peer *from, int task, const Variant &arg);
	void SvAddBot(Peer *from, int task, const Variant &arg);
	void SvPlayerInfo(Peer *from, int task, const Variant &arg);
	void SvResyncDone(Peer *from, int task, const Variant &arg);

public:
	TankServer(const GameInfo &info, const SafePtr<LobbyClient> &announcer);
	~TankServer(void);

	// closes all connections; safe to call from inside a network callback
	void ShutDown();

	// called once per main loop iteration outside of any network callback
	void Update();

	// the host's own client has saved its level for the resynchronization
	void OnSnapshot(int epoch, const std::vector<char> &data);

	// the host changed a balance value (F9): every peer applies it at the same frame
	void ChangeBalance(const std::string &name, float value);

	std::string GetStats() const;
};

///////////////////////////////////////////////////////////////////////////////
// end of file
