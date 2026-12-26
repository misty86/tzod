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
struct PlayerDescEx;
struct MapRestart;
class GC_Player;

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
	// Shared bot viewport, in world units. Defaults for old recordings.
	float botViewWidth = 1024, botViewHeight = 768;

	void RegisterHandlers();
	FILE *_recFile;
	void WriteRecord(unsigned char type, const void *data, size_t size);
	bool _replay;
	std::map<std::pair<int, unsigned int>, DWORD> _replayExpected; // (epoch, frame) -> checksum
	unsigned int _replayMatched, _replayDiffer;
	unsigned int _replayIdleUpdates; // Update() calls without a frame applied
	std::vector<char> _replayStream; // the recorded reliable stream
	std::vector<std::pair<size_t, size_t> > _replayPackets; // offset and size of each received packet
	size_t _replayFed;               // packets fed so far
	void FeedReplay();
	unsigned int _replayLastFrame;
	int _replayLastEpoch;
	void FinishReplay();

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
	std::vector<char> _mapData; // verified original map, including on clients that rejoined
	std::unique_ptr<MapRestart> _restart;
	void RestartMap(const MapRestart &restart);
	GC_Player *SetPlayerInfo(const PlayerDescEx &pde);
	void AddBot(const BotDesc &bd);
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
	float GetLeading() const { return _leading; } // the last reserve report, see CL_POST_LEADING
	size_t GetFramesQueued() const; // frames received and not applied yet

	void Connect(const string_t &hostaddr);

	// Replays: with --record a client writes the reliable stream from the server and its world
	// checksums to a file; StartReplay feeds the stream to the same handlers without a network,
	// steps the game as fast as it can and compares the checksums, then exits the process with
	// 0 - all match, 1 - a mismatch, 2 - nothing to compare or a bad file. Recordings are tied to
	// the build flavour (NETWORK_DEBUG changes the control packets) but not to the exe version.
	void StartReplay(const std::string &file);
	bool IsReplay() const { return _replay; }
	bool IsInOnlineGame() const { return _gameStarted && !_replay && !_hostLeft && _peer; }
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
	void ClPlayerLeft(Peer *from, int task, const Variant &arg);
	void ClPlayerBack(Peer *from, int task, const Variant &arg);
	void ClSnapshotRequest(Peer *from, int task, const Variant &arg);
	void ClSnapshotChunk(Peer *from, int task, const Variant &arg);
	void ClResync(Peer *from, int task, const Variant &arg);
	void ClRestart(Peer *from, int task, const Variant &arg);
	void ClBalance(Peer *from, int task, const Variant &arg);
	void ClEvent(Peer *from, int task, const Variant &arg);
};

///////////////////////////////////////////////////////////////////////////////
// end of file
