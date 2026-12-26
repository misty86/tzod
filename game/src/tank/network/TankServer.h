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
	std::map<unsigned int, ControlPacket> pending; // control packets by frame, from both paths
	PlayerDesc          desc;
	BitCounter<128>     leading;    // whether the packet came in time, for the last 128 frames
	ControlPacket       lastCtrl;   // repeated for a frame whose packet came too late
	int                 reserveMin; // the fewest packets ahead of the frames sent since the last report (-1 - late)
	DWORD               lastRecvTick; // the last control packet came then
	bool                descValid;
	bool                ready;
	bool                dead;       // disconnected; removed by TankServer::Update
	bool                returning;  // takes the slot of a player who left the running game
	bool                resyncDone; // loaded the current snapshot

	PeerServer(NetHost *host, ENetPeer *peer);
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
	unsigned int _framesSent;    // since the start or the last resync
	unsigned int _eventsSent;    // stamped events counted in FrameMsg::eventsBefore
	std::deque<FrameMsg> _recentFrames; // repeated in every unreliable frame bundle
	// The server sends frames by its own clock and never waits for a late player: his last
	// packet is repeated for him. Only the first frame of a timeline waits for everybody a little.
	double _nextFrameTime;    // timeGetTime() ms
	DWORD _timelineStart;     // the game started or a resync finished then
	bool _gameStarted;
	bool _shutDown;

	// resynchronization: while a player returns, every peer loads a snapshot of the host's level
	bool  _resync;
	bool  _restarting = false;
	int   _resyncEpoch;       // also the epoch of the control packets and frames
	DWORD _resyncStart;
	unsigned short _returningId; // 0 if the returning player is gone
	std::vector<unsigned short> _leftDuringResync; // announced once the resync is over
	bool  _balanceChangedDuringResync;
	std::map<unsigned int, DWORD> _checksums; // frame -> the first checksum received for it
	DWORD _lastDesyncResync;  // when a desync last started a resync (0 - never)

	BalanceList _balance;     // the host's values; every peer gets them on connect and before a resync

	std::unique_ptr<NetHost> _host;

	SafePtr<LobbyClient> _announcer;

#ifdef NETWORK_DEBUG
	typedef std::map<unsigned int, DWORD> FrameToCSMap;
	FrameToCSMap _frame2cs;
#endif

	void StartTimeline();
	void SendFrames();
	void SendFrame();

	void OnConnect(ENetPeer *peer);
	void OnDisconnect(Peer *who, int err);
	void RemoveClient(const SafePtr<PeerServer> &who);
	void Reject(PeerServer *who, const std::string &reason);
	void Kick(PeerServer *who, const char *reason);
	void CheckAllReady();
	void AssignTeamSkin(PlayerDesc &desc, unsigned short editingId = 0) const;
	void BeginResync(PeerServer *returning);
	void BeginNewEpoch();
	void CheckResyncComplete();
	bool IsHostClient(const PeerServer *peer) const;
	const PlayerDescEx* FindPlayerInfo(unsigned short id) const;

	void BroadcastTextMessage(const std::string &msg);
	// a message that changes the game, applied by every player right before the next frame
	void BroadcastEvent(int func, const Variant &arg);

	// remote functions
	void SvControl(Peer *from, int task, const Variant &arg);
	void SvTextMessage(Peer *from, int task, const Variant &arg);
	void SvPlayerReady(Peer *from, int task, const Variant &arg);
	void SvAddBot(Peer *from, int task, const Variant &arg);
	void SvPlayerInfo(Peer *from, int task, const Variant &arg);
	void SvResyncDone(Peer *from, int task, const Variant &arg);
	void SvChecksum(Peer *from, int task, const Variant &arg);

public:
	TankServer(const GameInfo &info, const SafePtr<LobbyClient> &announcer);
	~TankServer(void);

	// closes all connections; safe to call from inside a network callback
	void ShutDown();

	// called once per main loop iteration outside of any network callback
	void Update();

	// Local host only. No remote request can start another match.
	bool RestartMap();

	// the host's own client has saved its level for the resynchronization
	void OnSnapshot(int epoch, const std::vector<char> &data);

	// the host changed a balance value (F9): every peer applies it at the same frame
	void ChangeBalance(const std::string &name, float value);

	std::string GetStats() const;
};

///////////////////////////////////////////////////////////////////////////////
// end of file
