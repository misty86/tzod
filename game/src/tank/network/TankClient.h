// TankClient.h

#pragma once


#include "Socket.h"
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
	SafePtr<Peer> _peer;
	int _frame;
	ControlPacketVector _ctrl;
	float _leading;
	bool _hasCtrl;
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
	void SendControl(const ControlPacket &cp); // вызов функции завершает кадр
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
};

///////////////////////////////////////////////////////////////////////////////
// end of file
