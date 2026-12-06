// TankClient.h

#pragma once


#include "NetHost.h"
#include "ControlPacket.h"


/////////////////////////////////////////////////////////

struct NetworkStats
{
	size_t  bytesSent;
	size_t  bytesRecv;
	size_t  bytesPending;
};

struct ControlPacket;
struct PlayerDesc;
struct BotDesc;

class Peer;
class Variant;


class TankClient
{
public:
	std::unique_ptr<NetHost> _host;
	SafePtr<Peer> _peer;
	unsigned int _frame;      // control packets sent in this epoch (the sequence number of the next one)
	float _leading;

	// UDP lockstep (see ControlPacket.h): frames from both paths, the events that apply between them
	int _epoch;
	std::map<unsigned int, FrameMsg> _frames;
	unsigned int _frameNext;  // the next frame to apply
	static const unsigned int CHECKSUM_INTERVAL = 32; // frames
	unsigned int _eventsReceived;
	struct PendingEvent
	{
		unsigned int frame;
		void (TankClient::*handler)(Peer *, int, const Variant &);
		Variant arg;
	};
	std::deque<PendingEvent> _events;
	EventStamp _stamp;
	bool _stampValid;
	bool Defer(void (TankClient::*handler)(Peer *, int, const Variant &), const Variant &arg);
	void RunEvents();
	ControlPacketVector _recentCtrl; // the last packets sent, repeated in every unreliable bundle
	void PostControl(const ControlPacket &cp);
	void SetStartingInputDelay();
	DWORD _waitStart;         // waiting for a frame since (diagnostics)
	DWORD _statStart;         // waits for frames over the last 10 s, written to the log
	unsigned int _statWaits, _statWaitMs, _statWaitMax;
	bool _gameStarted;

	void OnDisconnect(Peer *, int err);
	void ProtocolError(const char *what); // drops the connection after malformed data from the server
	bool _hostLeft;

	// the server's limits are applied to the config for the time of the game only
	struct SavedConf
	{
		bool valid;
		int timelimit;
		int fraglimit;
		float fps;
		bool nightmode;
	} _savedConf;
	void RestoreConf();

	// resynchronization (see TankServer.cpp); the level is saved and loaded from Update(),
	// never from inside a network callback, which may run in the middle of Level::TimeStep
	bool _snapshotRequested;
	int  _snapshotEpoch;
	bool _loadPending;
	int  _resyncEpoch;
	std::vector<char> _snapshot;
	bool _inProgress; // joined a running game: it starts with the first snapshot

	// a client plays with the host's balance and gets its own values back after the game
	std::vector<std::pair<std::string, float> > _balanceBackup;
	bool _balanceReceived;

public:
	int _latency;

private:
	unsigned short _clientId;
	NetworkStats _stats;

public:
	TankClient(void);
	~TankClient(void);

	unsigned short GetId() const { return _clientId; }
	float GetLeading() const { return _leading; } // 0..1, see CL_POST_LEADING
	bool WasLastRecently() const; // the server waited for us within the last half second
	DWORD _lastArrivalTick;

	void Connect(const string_t &hostaddr);
	void ShutDown();

	// called once per main loop iteration outside of any network callback
	void Update();
	bool IsReturning() const { return _inProgress && !_gameStarted; }

	void SendPlayerReady(bool ready);
	void SendAddBot(const BotDesc &bot);
	void SendPlayerInfo(const PlayerDesc &pd);
	void SendTextMessage(const std::string &msg);
	void SendControl(const ControlPacket &cp);
	void FlushDelayedControl(); // --fakelag test aid
	std::deque<std::pair<DWORD, ControlPacket> > _delayedCtrl;
	bool RecvControl(ControlPacketVector &result);

	void GetStatistics(NetworkStats *pStats);



	Delegate<void()> eventPlayersUpdate;
	Delegate<void()> eventStartGame;
	Delegate<void(unsigned short, bool)> eventPlayerReady;
	Delegate<void(const std::string&)> eventTextMessage;
	Delegate<void(const std::string&)> eventErrorMessage;
	Delegate<void()> eventConnected;


private:
	// remote functions
	void ClTextMessage(Peer *from, int task, const Variant &arg);
	void ClErrorMessage(Peer *from, int task, const Variant &arg);
	void ClGameInfo(Peer *from, int task, const Variant &arg);
	void ClSetId(Peer *from, int task, const Variant &arg);
	void ClPlayerQuit(Peer *from, int task, const Variant &arg);
	void ClControl(Peer *from, int task, const Variant &arg);
	void ClPlayerReady(Peer *from, int task, const Variant &arg);
	void ClStartGame(Peer *from, int task, const Variant &arg);
	void ClAddBot(Peer *from, int task, const Variant &arg);
	void ClSetPlayerInfo(Peer *from, int task, const Variant &arg);
	void ClLeading(Peer *from, int task, const Variant &arg);
	void ClYouAreLast(Peer *from, int task, const Variant &arg);
	void ClPlayerLeft(Peer *from, int task, const Variant &arg);
	void ClPlayerBack(Peer *from, int task, const Variant &arg);
	void ClSnapshotRequest(Peer *from, int task, const Variant &arg);
	void ClSnapshotChunk(Peer *from, int task, const Variant &arg);
	void ClResync(Peer *from, int task, const Variant &arg);
	void ClBalance(Peer *from, int task, const Variant &arg);
	void ClEvent(Peer *from, int task, const Variant &arg);
};

///////////////////////////////////////////////////////////////////////////////
// end of file
