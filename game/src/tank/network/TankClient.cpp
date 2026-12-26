// TankClient.cpp
///////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "TankClient.h"
#include "ClientFunctions.h"
#include "ServerFunctions.h"
#include "CommonTypes.h"
#include "ControlPacket.h"
#include "Peer.h"

#include "core/debug.h"
#include "core/Application.h"

#include "ui/gui_desktop.h"
#include "ui/GuiManager.h"

#include "gc/ai.h"
#include "gc/Player.h"

#include "config/Config.h"
#include "config/Language.h"

#include "fs/FileSystem.h"

#include "Macros.h"
#include "functions.h"
#include "Level.h"
#include "script.h"

#include "TankServer.h"

///////////////////////////////////////////////////////////////////////////////

// A recording: the signature, then records of a type byte, a 32-bit size and the data
static const char REC_SIGNATURE[8] = { 'T', 'Z', 'R', 'E', 'C', '1', 0, 0 };
enum
{
	REC_STREAM   = 0, // bytes of the reliable stream from the server, as they came
	REC_CHECKSUM = 1, // WorldChecksum of this client's world
};
static const unsigned int REPLAY_IDLE_UPDATES = 30; // the replay is over after this many calls without progress

///////////////////////////////////////////////////////////////////////////////

TankClient::TankClient(void)
  : _frame(0)
  , _clientId(0)
  , _leading(0)
  , _gameStarted(false)
  , _latency(1)
  , _epoch(0)
  , _frameNext(0)
  , _eventsReceived(0)
  , _stampValid(false)
  , _waitStart(0)
  , _statStart(0)
  , _statWaits(0)
  , _statWaitMs(0)
  , _statWaitMax(0)
  , _hostLeft(false)
  , _snapshotRequested(false)
  , _snapshotEpoch(0)
  , _loadPending(false)
  , _resyncEpoch(0)
  , _inProgress(false)
  , _balanceReceived(false)
  , _recFile(NULL)
  , _replay(false)
  , _replayMatched(0)
  , _replayDiffer(0)
  , _replayIdleUpdates(0)
  , _replayFed(0)
  , _replayLastFrame(0)
  , _replayLastEpoch(0)
{
	ZeroMemory(&_stats, sizeof(NetworkStats));
	ZeroMemory(&_savedConf, sizeof(_savedConf));
}

TankClient::~TankClient(void)
{
	ShutDown();
}

void TankClient::Connect(const string_t &hostaddr)
{
	g_app->InitNetwork();


	//
	// get ip address
	//

	std::istringstream buf(hostaddr);
	string_t sv;
	std::getline(buf, sv, ':');

	unsigned short port = g_conf.sv_port.GetInt();
	buf >> port;


	ENetAddress addr;
	addr.port = port;
	if( enet_address_set_host(&addr, sv.c_str()) ) // an IP address or a host name
	{
		TRACE("cl: ERROR - Unable to resolve '%s'", sv.c_str());
		OnDisconnect(NULL, -1);
		return;
	}

	TRACE("cl: connecting to %s:%u (UDP)", sv.c_str(), port);
	ClTextMessage(NULL, -1, Variant(g_lang.net_msg_connecting.Get()));

	ENetPeer *enetPeer = NULL;
	try
	{
		_host.reset(new NetHost(0, 1));
		enetPeer = _host->Connect(addr);
	}
	catch( const std::exception &e )
	{
		TRACE("cl: %s", e.what());
	}
	if( !enetPeer )
	{
		OnDisconnect(NULL, -1);
		return;
	}

	_peer = WrapRawPtr(new Peer(_host.get(), enetPeer));
	_peer->eventDisconnect.bind(&TankClient::OnDisconnect, this);

	if( !g_cmdline.record.empty() )
	{
		_recFile = fopen(g_cmdline.record.c_str(), "wb");
		if( _recFile )
		{
			fwrite(REC_SIGNATURE, 1, sizeof(REC_SIGNATURE), _recFile);
			_peer->onReliableData = [this](const void *data, size_t size) { WriteRecord(REC_STREAM, data, size); };
			TRACE("cl: recording to %s", g_cmdline.record.c_str());
		}
		else
			TRACE("cl: could not open %s for recording", g_cmdline.record.c_str());
	}

	RegisterHandlers();
	// ENet reports a failed connection as a disconnect after its timeout
}

void TankClient::RegisterHandlers()
{
	_peer->RegisterHandler(CL_POST_TEXTMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankClient::ClTextMessage, this));
	_peer->RegisterHandler(CL_POST_ERRORMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankClient::ClErrorMessage, this));
	_peer->RegisterHandler(CL_POST_GAMEINFO, VariantTypeId<GameInfo>(), CreateDelegate(&TankClient::ClGameInfo, this));
	_peer->RegisterHandler(CL_POST_SETID, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClSetId, this));
	_peer->RegisterHandler(CL_POST_PLAYERQUIT, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerQuit, this));
	_peer->RegisterHandler(CL_POST_CONTROL, VariantTypeId<FrameBundle>(), CreateDelegate(&TankClient::ClControl, this));
	_peer->RegisterHandler(CL_POST_EVENT, VariantTypeId<EventStamp>(), CreateDelegate(&TankClient::ClEvent, this));
	_peer->RegisterHandler(CL_POST_PLAYER_READY, VariantTypeId<PlayerReady>(), CreateDelegate(&TankClient::ClPlayerReady, this));
	_peer->RegisterHandler(CL_POST_STARTGAME, VariantTypeId<bool>(), CreateDelegate(&TankClient::ClStartGame, this));
	_peer->RegisterHandler(CL_POST_ADDBOT, VariantTypeId<BotDesc>(), CreateDelegate(&TankClient::ClAddBot, this));
	_peer->RegisterHandler(CL_POST_PLAYERINFO, VariantTypeId<PlayerDescEx>(), CreateDelegate(&TankClient::ClSetPlayerInfo, this));
	_peer->RegisterHandler(CL_POST_LEADING, VariantTypeId<float>(), CreateDelegate(&TankClient::ClLeading, this));
	_peer->RegisterHandler(CL_POST_PLAYERLEFT, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerLeft, this));
	_peer->RegisterHandler(CL_POST_PLAYERBACK, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerBack, this));
	_peer->RegisterHandler(CL_POST_SNAPSHOT_REQUEST, VariantTypeId<int>(), CreateDelegate(&TankClient::ClSnapshotRequest, this));
	_peer->RegisterHandler(CL_POST_SNAPSHOT_CHUNK, VariantTypeId<SnapshotChunk>(), CreateDelegate(&TankClient::ClSnapshotChunk, this));
	_peer->RegisterHandler(CL_POST_RESYNC, VariantTypeId<int>(), CreateDelegate(&TankClient::ClResync, this));
	_peer->RegisterHandler(CL_POST_RESTART, VariantTypeId<MapRestart>(), CreateDelegate(&TankClient::ClRestart, this));
	_peer->RegisterHandler(CL_POST_BALANCE, VariantTypeId<BalanceList>(), CreateDelegate(&TankClient::ClBalance, this));
}

void TankClient::OnDisconnect(Peer *peer, int err)
{
	if( _gameStarted )
	{
		// Without the server no frames arrive and the game stands still. The players
		// see why and leave through the menu.
		TRACE("cl: lost connection to the server (%d)", err);
		if( !_hostLeft )
		{
			_hostLeft = true;
			ClTextMessage(peer, -1, Variant(g_lang.net_msg_host_left.Get()));
		}
		return;
	}

	Variant arg(g_lang.net_msg_connection_failed.Get());
	if( err )
	{
		ClErrorMessage(peer, -1, arg);
	}
	else
	{
		ClTextMessage(peer, -1, arg);
	}
}

void TankClient::WriteRecord(unsigned char type, const void *data, size_t size)
{
	if( !_recFile )
		return;
	unsigned int size32 = (unsigned int) size;
	fwrite(&type, 1, 1, _recFile);
	fwrite(&size32, sizeof(size32), 1, _recFile);
	fwrite(data, 1, size, _recFile);
	fflush(_recFile); // a crash or a killed process must not lose the end of the game
}

void TankClient::StartReplay(const std::string &file)
{
	TRACE("replay: %s", file.c_str());
	_replay = true;

	std::vector<char> rec;
	if( FILE *f = fopen(file.c_str(), "rb") )
	{
		char buf[65536];
		size_t n;
		while( (n = fread(buf, 1, sizeof(buf), f)) > 0 )
			rec.insert(rec.end(), buf, buf + n);
		fclose(f);
	}
	if( rec.size() < sizeof(REC_SIGNATURE) || memcmp(&rec[0], REC_SIGNATURE, sizeof(REC_SIGNATURE)) )
	{
		TRACE("replay: ERROR - not a recording");
		FinishReplay();
		return;
	}

	_peer = WrapRawPtr(new Peer(NULL, NULL));
	_peer->eventDisconnect.bind(&TankClient::OnDisconnect, this);
	RegisterHandlers();

	// The expected checksums are compared as the frames are applied. The packets of the stream
	// are fed as the game consumes the frames (see FeedReplay); the events keep their stamps,
	// so the game goes exactly as it went for the recording client.
	size_t pos = sizeof(REC_SIGNATURE);
	while( pos + 5 <= rec.size() )
	{
		unsigned char type = (unsigned char) rec[pos];
		unsigned int size;
		memcpy(&size, &rec[pos + 1], sizeof(size));
		pos += 5;
		if( size > rec.size() - pos )
			break; // the end of a recording cut by a crash
		if( REC_STREAM == type )
		{
			_replayPackets.push_back(std::make_pair(_replayStream.size(), (size_t) size));
			_replayStream.insert(_replayStream.end(), rec.begin() + pos, rec.begin() + pos + size);
		}
		else if( REC_CHECKSUM == type && sizeof(WorldChecksum) == size )
		{
			WorldChecksum cs;
			memcpy(&cs, &rec[pos], sizeof(cs));
			_replayExpected[std::make_pair(cs.epoch, cs.frame)] = cs.value;
		}
		pos += size;
	}
	TRACE("replay: %u packets, %u checksums", (unsigned) _replayPackets.size(), (unsigned) _replayExpected.size());
	FeedReplay();
}

void TankClient::FeedReplay()
{
	// the client keeps at most 1000 frames ahead; a resync waits for the frames before it
	while( _peer && _replayFed < _replayPackets.size() && 0 == _peer->GetPending() && !_loadPending &&
	       GetFramesQueued() < 300 )
	{
		const std::pair<size_t, size_t> &p = _replayPackets[_replayFed++];
		_peer->OnReceive(&_replayStream[p.first], p.second, NetHost::CHANNEL_RELIABLE);
	}
}

void TankClient::FinishReplay()
{
	int code = _replayDiffer ? 1 : (_replayMatched ? 0 : 2);
	TRACE("replay: %s - %u checksums match, %u differ, %u expected; last frame %u (epoch %d)",
		0 == code ? "OK" : "FAILED", _replayMatched, _replayDiffer, (unsigned) _replayExpected.size(),
		_replayLastFrame, _replayLastEpoch);
	ExitProcess(code); // a test aid: the shutdown of a level in the middle of a game is not worth it
}

void TankClient::ShutDown()
{
	if( _recFile )
	{
		fclose(_recFile);
		_recFile = NULL;
	}
	if( _peer )
	{
		_peer->Close();
		_peer = NULL;
	}
	if( _host )
		_host->ShutDown();
	RestoreConf();
}

void TankClient::RestoreConf()
{
	for( size_t i = 0; i < _balanceBackup.size(); ++i )
		SetBalance(_balanceBackup[i].first, _balanceBackup[i].second);
	_balanceBackup.clear();

	if( _savedConf.valid )
	{
		_savedConf.valid = false;
		g_conf.sv_timelimit.SetInt(_savedConf.timelimit);
		g_conf.sv_fraglimit.SetInt(_savedConf.fraglimit);
		g_conf.sv_fps.SetFloat(_savedConf.fps);
		g_conf.sv_nightmode.Set(_savedConf.nightmode);
	}
}

void TankClient::ProtocolError(const char *what)
{
	TRACE("cl: protocol error - %s", what);
	if( _peer )
		_peer->Close(); // nothing more is dispatched from this connection
	OnDisconnect(GetRawPtr(_peer), -1);
}

void TankClient::SendTextMessage(const std::string &msg)
{
	if( _peer )
		_peer->Post(SV_POST_TEXTMESSAGE, Variant(msg));
}

void TankClient::SendControl(const ControlPacket &cp)
{
	assert(_gameStarted);

	//if( g_conf.sv_latency.GetInt() < _latency && _latency > 1 )
	//{
	//	--_latency;
	//	TRACE("cl: packet skipped");
	//	return;     // skip packet
	//}

	if( g_cmdline.fakeLag > 0 )
		_delayedCtrl.push_back(std::make_pair(timeGetTime() + g_cmdline.fakeLag, cp));
	else
		PostControl(cp);
}

void TankClient::PostControl(const ControlPacket &cp)
{
	if( !_peer )
		return;

	// reliably, and again with the last few in an unreliable bundle: a lost datagram is covered
	// by the next one instead of waiting for the resend
	static const size_t REPEATED = 8;
	_recentCtrl.push_back(cp);
	if( _recentCtrl.size() > REPEATED )
		_recentCtrl.erase(_recentCtrl.begin());

	Variant reliable;
	reliable.ChangeType(VariantTypeId<ControlBundle>());
	ControlBundle &one = reliable.Value<ControlBundle>();
	one.epoch = _epoch;
	one.seq = _frame;
	one.packets.push_back(cp);
	_peer->Post(SV_POST_CONTROL, reliable);

	Variant bundle;
	bundle.ChangeType(VariantTypeId<ControlBundle>());
	ControlBundle &all = bundle.Value<ControlBundle>();
	all.epoch = _epoch;
	all.seq = _frame + 1 - (unsigned int) _recentCtrl.size();
	all.packets = _recentCtrl;
	_peer->PostUnreliable(SV_POST_CONTROL, bundle);

	_frame++;


	//if( g_conf.sv_latency.GetInt() > _latency )
	//{
	//	++_latency;
	//	SendControl(cp); // duplicate packet
	//	TRACE("cl: packet duplicated");
	//}
}

void TankClient::SendPlayerReady(bool ready)
{
	if( _peer && !_gameStarted )
		_peer->Post(SV_POST_PLAYERREADY, Variant(ready));
}

void TankClient::SendAddBot(const BotDesc &bot)
{
	if( _peer )
		_peer->Post(SV_POST_ADDBOT, Variant(bot));
}

void TankClient::SendPlayerInfo(const PlayerDesc &pd)
{
	if( _peer )
		_peer->Post(SV_POST_PLAYERINFO, Variant(pd));
}

void TankClient::GetStatistics(NetworkStats *pStats)
{
	if( !_delayedCtrl.empty() )
		FlushDelayedControl();
	if( !_peer )
	{
		ZeroMemory(pStats, sizeof(NetworkStats));
		return;
	}
	pStats->bytesSent = _peer->GetTrafficOut();
	pStats->bytesRecv = _peer->GetTrafficIn();
	pStats->bytesPending = _peer->GetPending() + _frames.size();

//	memcpy(pStats, &_stats, sizeof(NetworkStats));
}

void TankClient::ClGameInfo(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted || _savedConf.valid )
	{
		ProtocolError("unexpected game info");
		return;
	}

	GameInfo gi = arg.Value<GameInfo>();
	gi.cMapName[MAX_PATH - 1] = 0; // raw bytes from the network
	gi.cServerName[MAX_SRVNAME - 1] = 0;

	if( !_replay && 0 != memcmp(gi.exeVer, g_md5.bytes, 16) ) // a replay checks another exe on purpose
	{
		ClErrorMessage(NULL, -1, Variant(g_lang.net_connect_error_server_version.Get()));
		return;
	}

	if( !gi.cMapName[0] || strstr(gi.cMapName, "..") || strpbrk(gi.cMapName, "\\/:") )
	{
		ProtocolError("bad map name");
		return;
	}

	_savedConf.valid = true;
	_savedConf.timelimit = g_conf.sv_timelimit.GetInt();
	_savedConf.fraglimit = g_conf.sv_fraglimit.GetInt();
	_savedConf.fps = g_conf.sv_fps.GetFloat();
	_savedConf.nightmode = g_conf.sv_nightmode.Get();

	g_conf.sv_timelimit.SetInt(gi.timelimit);
	g_conf.sv_fraglimit.SetInt(gi.fraglimit);
	g_conf.sv_fps.SetInt(gi.server_fps);
	g_conf.sv_nightmode.Set(gi.nightmode);

	std::string path = DIR_MAPS;
	path += "\\";
	path += gi.cMapName;
	path += ".map";

	try
	{
		SafePtr<FS::File> f = g_fs->Open(path);

		MD5_CTX md5;

		{
			SafePtr<FS::MemMap> m = f->QueryMap();
			MD5Init(&md5);
			MD5Update(&md5, m->GetData(), m->GetSize());
			MD5Final(&md5);
			_mapData.assign(m->GetData(), m->GetData() + m->GetSize());
		}

		if( 0 != memcmp(gi.mapVer, md5.digest, 16) )
		{
			ClErrorMessage(NULL, -1, Variant(g_lang.net_connect_error_map_version.Get()));
			return;
		}

		g_level->Clear();
		_inProgress = gi.inProgress;
		if( !_inProgress )
			g_level->init_newdm(f->QueryStream(), gi.seed);
		// else the level comes with the first snapshot (see ClResync)
	}
	catch( const std::exception &e )
	{
		ClErrorMessage(NULL, -1, Variant(std::string(e.what())));
		return;
	}

//	g_level->PauseLocal(true); // paused until game is started

	g_conf.cl_map.Set(gi.cMapName);
	g_conf.ui_showmsg.Set(true);

	if( eventConnected )
	{
		INVOKE(eventConnected) ();
	}
}

void TankClient::ClSetId(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted )
	{
		ProtocolError("unexpected id");
		return;
	}
	_clientId = arg.Value<unsigned short>();
}

void TankClient::ClPlayerReady(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted )
		return;
	if( eventPlayerReady )
	{
		INVOKE(eventPlayerReady) (arg.Value<PlayerReady>().id, arg.Value<PlayerReady>().ready);
	}
}

void TankClient::ClStartGame(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted )
		return;
	g_level->PrepareMapRoster();
	_gameStarted = true;
	_epoch = 0;
	_frameNext = 0;
	_eventsReceived = 0;
	SetStartingInputDelay();


//	g_level->PauseLocal(false);

	if( eventStartGame )
	{
		INVOKE(eventStartGame) ();
	}
}

void TankClient::ClSetPlayerInfo(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted )
	{
		ProtocolError("player info after the start");
		return;
	}

	SetPlayerInfo(arg.Value<PlayerDescEx>());
	if( eventPlayersUpdate )
		INVOKE(eventPlayersUpdate) ();
}

GC_Player *TankClient::SetPlayerInfo(const PlayerDescEx &pde)
{
	GC_Player *player = NULL;

	//
	// find existing player or create new one
	//

	FOREACH(g_level->GetList(LIST_players), GC_Player, p)
	{
		if( p->IsKilled() ) continue;
		if( p->GetNetworkID() == pde.id )
		{
			player = p;
			break;
		}
	}

	if( !player )
	{
		if( GetId() == pde.id )
		{
			player = new GC_PlayerLocal();
			const string_t &profile = g_conf.cl_playerinfo.profile.Get();
			if( profile.empty() )
			{
				static_cast<GC_PlayerLocal *>(player)->SelectFreeProfile();
			}
			else
			{
				static_cast<GC_PlayerLocal *>(player)->SetProfile(profile);
			}
		}
		else
		{
			player = new GC_PlayerRemote(pde.id);
		}
	}

	player->SetClass(pde.pd.cls);
	player->SetNick(pde.pd.nick);
	player->SetSkin(pde.pd.skin);
	player->SetTeam(pde.pd.team);
	player->UpdateSkin();
	return player;
}

void TankClient::ClTextMessage(Peer *from, int task, const Variant &arg)
{
	if( g_gui )
	{
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(arg.Value<std::string>());
	}
	if( eventTextMessage )
	{
		INVOKE(eventTextMessage) (arg.Value<std::string>());
	}
}

void TankClient::ClErrorMessage(Peer *from, int task, const Variant &arg)
{
	if( g_gui )
	{
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(arg.Value<std::string>());
	}
	if( eventErrorMessage )
	{
		INVOKE(eventErrorMessage) (arg.Value<std::string>());
	}
}

void TankClient::ClPlayerQuit(Peer *from, int task, const Variant &arg)
{
	unsigned short id = arg.Value<unsigned short>();

	ObjectList::iterator it = g_level->GetList(LIST_players).begin();
	while( it != g_level->GetList(LIST_players).end() )
	{
		if( GC_PlayerRemote *p = dynamic_cast<GC_PlayerRemote*>(*it) )
		{
			if( !p->IsKilled() && p->GetNetworkID() == id )
			{
				if( g_gui )
				{
					char buf[256];
					_snprintf_s(buf, _TRUNCATE, g_lang.net_msg_player_left.Get().c_str(), p->GetNick().c_str());
					static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(buf);
				}
				p->Kill();
				break;
			}
		}
		++it;
	}

	if( eventPlayersUpdate )
	{
		INVOKE(eventPlayersUpdate) ();
	}
}

void TankClient::ClAddBot(Peer *from, int task, const Variant &arg)
{
	if( _gameStarted )
	{
		ProtocolError("bot added after the start");
		return;
	}
	AddBot(arg.Value<BotDesc>());
	if( eventPlayersUpdate )
		INVOKE(eventPlayersUpdate) ();
}

void TankClient::AddBot(const BotDesc &bd)
{
	GC_PlayerAI *ai = new GC_PlayerAI();

	ai->SetClass(bd.pd.cls);
	ai->SetNick(bd.pd.nick);
	ai->SetSkin(bd.pd.skin);
	ai->SetTeam(bd.pd.team);
	ai->SetLevel(std::max(0U, std::min(AI_MAX_LEVEL, bd.level)));
	ai->UpdateSkin();
	TRACE("cl: bot '%s' added (team %d, class '%s', skin '%s', level %u)", bd.pd.nick.c_str(), bd.pd.team, bd.pd.cls.c_str(), bd.pd.skin.c_str(), bd.level);
}

void TankClient::ClControl(Peer *from, int task, const Variant &arg)
{
	// reliable (one frame) and unreliable (the last few again); whichever comes first is used
	if( !_gameStarted )
		return;
	const FrameBundle &frames = arg.Value<FrameBundle>();
	for( size_t i = 0; i < frames.size(); ++i )
	{
		const FrameMsg &f = frames[i];
		if( f.epoch == _epoch && f.index >= _frameNext && f.index < _frameNext + 1000 && !_frames.count(f.index) )
			_frames[f.index] = f;
	}
}

void TankClient::ClEvent(Peer *from, int task, const Variant &arg)
{
	_stamp = arg.Value<EventStamp>();
	_stampValid = true; // for the message that follows
}

bool TankClient::Defer(void (TankClient::*handler)(Peer *, int, const Variant &), const Variant &arg)
{
	// A stamped message waits until every frame before its stamp has been applied, so it changes
	// the game at the same frame on every peer even though frames can overtake it.
	if( !_stampValid )
		return false;
	_stampValid = false;
	PendingEvent e = { _stamp.frame, handler, arg };
	_events.push_back(e);
	if( _stamp.counted )
		++_eventsReceived;
	RunEvents();
	return true;
}

void TankClient::RunEvents()
{
	// No more simulation frames are consumed on the results screen. A host
	// snapshot requested by a returning peer must still be allowed to run.
	while( !_events.empty() && (_events.front().frame <= _frameNext || g_level->_limitHit) )
	{
		PendingEvent e = _events.front();
		_events.pop_front();
		(this->*e.handler)(GetRawPtr(_peer), -1, e.arg);
	}
}

void TankClient::ClLeading(Peer *from, int task, const Variant &arg)
{
	_leading = arg.Value<float>();
	if( _gameStarted && g_level )
		g_level->_scheduler.OnReserveReport((int) _leading);
}

size_t TankClient::GetFramesQueued() const
{
	size_t n = 0;
	while( _frames.count(_frameNext + (unsigned int) n) )
		++n;
	return n;
}

static GC_Player* FindNetworkPlayer(unsigned short id)
{
	FOREACH( g_level->GetList(LIST_players), GC_Player, p )
	{
		if( !p->IsKilled() && dynamic_cast<GC_PlayerHuman *>(p) && p->GetNetworkID() == id )
			return p;
	}
	return NULL;
}

static void WriteMessage(const std::string &fmt, const std::string &nick)
{
	if( g_gui )
	{
		char buf[256];
		_snprintf_s(buf, _TRUNCATE, fmt.c_str(), nick.c_str());
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(buf);
	}
}

void TankClient::ClPlayerLeft(Peer *from, int task, const Variant &arg)
{
	if( Defer(&TankClient::ClPlayerLeft, arg) )
		return;
	// processed between frames, so it takes effect at the same frame on every peer
	if( !_gameStarted )
		return; // a returning player before his first snapshot
	if( GC_Player *p = FindNetworkPlayer(arg.Value<unsigned short>()) )
	{
		TRACE("cl: player '%s' left", p->GetNick().c_str());
		p->SetAbsent(true);
		WriteMessage(g_lang.net_msg_player_left.Get(), p->GetNick());
	}
}

void TankClient::ClPlayerBack(Peer *from, int task, const Variant &arg)
{
	if( Defer(&TankClient::ClPlayerBack, arg) )
		return;
	if( GC_Player *p = FindNetworkPlayer(arg.Value<unsigned short>()) )
	{
		TRACE("cl: player '%s' is back", p->GetNick().c_str());
		p->SetAbsent(false);
	}
	if( g_gui )
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(g_lang.net_msg_resync_done.Get());
}

void TankClient::ClSnapshotRequest(Peer *from, int task, const Variant &arg)
{
	if( Defer(&TankClient::ClSnapshotRequest, arg) )
		return;
	// We have just consumed the last frame the server sent; the level is saved in Update()
	// before anything else can change it (no frames come until the resync is over).
	_snapshotRequested = true;
	_snapshotEpoch = arg.Value<int>();
}

void TankClient::ClSnapshotChunk(Peer *from, int task, const Variant &arg)
{
	const std::vector<char> &data = arg.Value<SnapshotChunk>().data;
	if( _snapshot.size() + data.size() > 64 * 1024 * 1024 )
	{
		ProtocolError("snapshot is too big");
		return;
	}
	_snapshot.insert(_snapshot.end(), data.begin(), data.end());
}

void TankClient::ClBalance(Peer *from, int task, const Variant &arg)
{
	if( Defer(&TankClient::ClBalance, arg) )
		return;
	// processed between frames like the control packets, so every peer changes at the same frame
	if( !_balanceReceived && !g_server )
	{
		size_t count;
		const BalanceVar *vars = GetBalanceVars(&count);
		for( size_t i = 0; i < count; ++i )
			_balanceBackup.push_back(std::make_pair(std::string(vars[i].name), *vars[i].value));
	}

	const BalanceList &list = arg.Value<BalanceList>();
	for( size_t i = 0; i < list.size(); ++i )
	{
		const auto &entry = list[i];
		if( !_finite(entry.value) ) continue;
		if( entry.name == "bot_view_width" || entry.name == "bot_view_height" )
		{
			if( entry.value > 0 && entry.value <= LEVEL_MAXSIZE * CELL_SIZE )
				(entry.name == "bot_view_width" ? botViewWidth : botViewHeight) = entry.value;
		}
		else SetBalance(entry.name, entry.value); // unknown names are ignored
	}

	// the host keeps what he tuned (the first message is only the initial copy of his own values)
	if( g_server && _balanceReceived && !_restart )
		SaveBalance(FILE_BALANCE);
	_balanceReceived = true;
}

void TankClient::ClResync(Peer *from, int task, const Variant &arg)
{
	// the frames that follow belong to the snapshot's timeline: wait until it is loaded
	_resyncEpoch = arg.Value<int>();
	_loadPending = true;
	_peer->Pause();
}

void TankClient::ClRestart(Peer *from, int task, const Variant &arg)
{
	const auto &restart = arg.Value<MapRestart>();
	if( !_gameStarted || _loadPending || restart.epoch <= _epoch ||
	    restart.slots.size() > MAX_PLAYERS || _mapData.empty() )
	{
		ProtocolError("unexpected map restart");
		return;
	}
	// Like snapshots, restart only in Update, outside simulation callbacks.
	_restart = std::make_unique<MapRestart>(restart);
	_resyncEpoch = restart.epoch;
	_loadPending = true;
	_peer->Pause();
}

void TankClient::RestartMap(const MapRestart &restart)
{
	const int latency = g_level->_scheduler.GetNetLatency();
	script_clear_commands(g_env.L);
	lua_newtable(g_env.L);
	lua_setglobal(g_env.L, "user");
	g_level->Clear();
	g_level->_scheduler.RestoreNetLatency(latency);
	// Weapons read the current host balance during map creation.
	ClBalance(nullptr, -1, Variant(restart.balance));
	g_level->init_newdm(SafePtr<FS::Stream>(new FS::MemoryStream(_mapData)), restart.seed);
	for( const auto &slot : restart.slots )
	{
		if( slot.botLevel >= 0 )
			AddBot({slot.player.pd, (unsigned)slot.botLevel});
		else
		{
			GC_Player *player = SetPlayerInfo(slot.player);
			if( slot.absent ) player->SetAbsent(true);
		}
	}
	g_level->PrepareMapRoster();
	TRACE("cl: map restarted, epoch %d, player %u, time %.2f", restart.epoch, GetId(), g_level->_time);
}

void TankClient::Update()
{
	if( _host )
		_host->Service(); // ENet resends lost datagrams and pings from here
	if( !_delayedCtrl.empty() )
		FlushDelayedControl();
	RunEvents(); // a snapshot request stamped with the last frame before a resync

	if( _replay )
		FeedReplay();
	if( _replay && !_loadPending && ++_replayIdleUpdates > REPLAY_IDLE_UPDATES )
	{
		// no frame applied for a while: the recording is over, the game hit its limit or got stuck
		if( _replayFed < _replayPackets.size() )
			TRACE("replay: stopped with %u of %u packets fed", (unsigned) _replayFed, (unsigned) _replayPackets.size());
		FinishReplay();
		return;
	}

	if( _snapshotRequested )
	{
		_snapshotRequested = false;
		std::vector<char> data;
		try
		{
			g_level->SaveSnapshot(data);
		}
		catch( const std::exception &e )
		{
			TRACE("cl: could not save the snapshot - %s", e.what());
			data.clear();
		}
		if( g_server && !data.empty() )
			g_server->OnSnapshot(_snapshotEpoch, data);
	}

	// a replay has the whole stream at once: the frames before the resync are applied first,
	// as they were for the recording client
	if( _loadPending && _peer && !(_replay && GetFramesQueued() > 0 && !g_level->_limitHit) )
	{
		_loadPending = false;
		try
		{
			if( _restart )
			{
				RestartMap(*_restart);
				_restart.reset();
			}
			else
			{
				TRACE("cl: loading snapshot %d (%u bytes)", _resyncEpoch, (unsigned) _snapshot.size());
				g_level->LoadSnapshot(_snapshot, GetId());
			}
		}
		catch( const std::exception &e )
		{
			TRACE("cl: could not load the level - %s", e.what());
			_snapshot.clear();
			ProtocolError(_restart ? "bad map restart" : "bad snapshot");
			return;
		}
		_snapshot.clear();

		// the packets in flight belong to the discarded timeline: a new epoch, counted from 0
		_epoch = _resyncEpoch;
		_frames.clear();
		_frameNext = 0;
		_events.clear();
		_eventsReceived = 0;
		_stampValid = false;
		_frame = 0;
		_recentCtrl.clear();
		_delayedCtrl.clear();
		_waitStart = 0;

		bool first = !_gameStarted;
		_gameStarted = true;
		SetStartingInputDelay(); // a returning player starts from cl_latency otherwise
		_peer->Post(SV_POST_RESYNC_DONE, Variant(_resyncEpoch));
		_peer->Resume();

		if( first && eventStartGame )
		{
			INVOKE(eventStartGame) ();
		}
	}
}

// The auto latency starts from cl_latency (0) and climbs one frame per stall, so the first seconds
// of a game, and of a return, stuttered. Start from what the measured round trip needs instead.
void TankClient::SetStartingInputDelay()
{
	if( !_peer || !g_conf.cl_autolatency.Get() || g_conf.sv_fps.GetFloat() <= 0 )
		return;
	float frameMs = 1000.0f / g_conf.sv_fps.GetFloat();
	int needed = (int) ceilf((float) _peer->GetRoundTripTime() / frameMs) + 1;
	needed = __min(needed, g_conf.sv_fps.GetInt()); // the auto latency's own limit
	g_level->_scheduler.RaiseNetLatency(needed, _peer->GetRoundTripTime());
}

void TankClient::FlushDelayedControl()
{
	DWORD now = timeGetTime();
	while( !_delayedCtrl.empty() && (int) (now - _delayedCtrl.front().first) >= 0 )
	{
		PostControl(_delayedCtrl.front().second);
		_delayedCtrl.pop_front();
	}
}

bool TankClient::RecvControl(ControlPacketVector &result)
{
	if( !_delayedCtrl.empty() )
		FlushDelayedControl();
	if( !_gameStarted )
		return false;

	RunEvents();
	std::map<unsigned int, FrameMsg>::iterator it = _frames.find(_frameNext);
	if( _frames.end() == it || _eventsReceived < it->second.eventsBefore )
	{
		// the frame, or a message that must be applied before it, is still on its way
		if( !_waitStart )
			_waitStart = timeGetTime();
		return false;
	}
	if( _waitStart )
	{
		DWORD waited = timeGetTime() - _waitStart;
		if( waited > 100 )
			TRACE("net: waited %u ms for frame %u (rtt %u ms)", waited, _frameNext, _peer ? _peer->GetRoundTripTime() : 0);
		_waitStart = 0;
		if( waited >= 10 ) // shorter ones are invisible: less than a frame of the screen
		{
			++_statWaits;
			_statWaitMs += waited;
			_statWaitMax = __max(_statWaitMax, waited);
		}
	}

	// the small stalls make the game jerky without showing above: a summary every 10 s
	DWORD now = timeGetTime();
	if( !_statStart )
		_statStart = now;
	else if( now - _statStart >= 10000 )
	{
		if( _statWaits )
			TRACE("net: %u waits for frames in %u s, %u ms in total, longest %u ms; input delay %d frames, rtt %u ms",
				_statWaits, (now - _statStart) / 1000, _statWaitMs, _statWaitMax, g_level->_scheduler.GetNetLatency(), _peer ? _peer->GetRoundTripTime() : 0);
		_statStart = now;
		_statWaits = _statWaitMs = _statWaitMax = 0;
	}

	// Level::Step applies one packet to every human player
	size_t humans = 0;
	FOREACH( g_level->GetList(LIST_players), GC_Player, p )
	{
		if( !p->IsKilled() && dynamic_cast<GC_PlayerHuman *>(p) )
			++humans;
	}
	if( it->second.ctrl.size() != humans )
	{
		ProtocolError("frame size does not match the number of players");
		return false;
	}

	// Every peer has the same world here: all frames before this one and all events stamped
	// with it are applied. A different checksum means a desync; the server resynchronizes.
	if( _peer && _frameNext > 0 && 0 == _frameNext % CHECKSUM_INTERVAL )
	{
		WorldChecksum cs = { _epoch, _frameNext, g_level->GetChecksum() };
		_peer->Post(SV_POST_CHECKSUM, Variant(cs));
		WriteRecord(REC_CHECKSUM, &cs, sizeof(cs));
		if( _replay )
		{
			std::map<std::pair<int, unsigned int>, DWORD>::const_iterator e = _replayExpected.find(std::make_pair(cs.epoch, cs.frame));
			if( _replayExpected.end() != e )
			{
				if( e->second == cs.value )
					++_replayMatched;
				else if( 0 == _replayDiffer++ )
					TRACE("replay: the world differs at frame %u (epoch %d)", cs.frame, cs.epoch);
			}
		}
	}
	_replayLastFrame = _frameNext;
	_replayLastEpoch = _epoch;
	_replayIdleUpdates = 0;

	result.swap(it->second.ctrl);
	_frames.erase(it);
	++_frameNext;
	return true;
}


///////////////////////////////////////////////////////////////////////////////
// end of file
