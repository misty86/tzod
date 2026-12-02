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

#include "TankServer.h"

///////////////////////////////////////////////////////////////////////////////

TankClient::TankClient(void)
  : _frame(0)
  , _clientId(0)
  , _leading(0)
  , _gameStarted(false)
  , _latency(1)
  , _hasCtrl(false)
  , _lastArrivalTick(0)
  , _hostLeft(false)
  , _snapshotRequested(false)
  , _snapshotEpoch(0)
  , _loadPending(false)
  , _resyncEpoch(0)
  , _inProgress(false)
  , _balanceReceived(false)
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


	sockaddr_in addr = {0};
	addr.sin_family = AF_INET;
	addr.sin_port   = htons(port);

	// try to convert string to ip address
	addr.sin_addr.s_addr = inet_addr(sv.c_str());

	if( addr.sin_addr.s_addr == INADDR_NONE )
	{
		// try to resolve string as host name
		hostent* he = gethostbyname(sv.c_str());
		if( NULL == he )
		{
			int err = WSAGetLastError();
			TRACE("client: ERROR - Unable to resolve IP-address (%u)", err);
			OnDisconnect(NULL, err ? err : -1);
			return;
		}
		addr.sin_addr.s_addr = *((u_long*)he->h_addr_list[0]);
	}


	//
	// connect
	//

	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	if( INVALID_SOCKET == s )
	{
		int err = WSAGetLastError();
		TRACE("cl: ERROR - Unable to create socket (%u)", WSAGetLastError());
		OnDisconnect(NULL, err ? err : -1);
		return;
	}

	TRACE("cl: connecting to %s", inet_ntoa(addr.sin_addr));
	ClTextMessage(NULL, -1, Variant(g_lang.net_msg_connecting.Get()));

	_peer = WrapRawPtr(new Peer(s));
	_peer->eventDisconnect.bind(&TankClient::OnDisconnect, this);

	_peer->RegisterHandler(CL_POST_TEXTMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankClient::ClTextMessage, this));
	_peer->RegisterHandler(CL_POST_ERRORMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankClient::ClErrorMessage, this));
	_peer->RegisterHandler(CL_POST_GAMEINFO, VariantTypeId<GameInfo>(), CreateDelegate(&TankClient::ClGameInfo, this));
	_peer->RegisterHandler(CL_POST_SETID, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClSetId, this));
	_peer->RegisterHandler(CL_POST_PLAYERQUIT, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerQuit, this));
	_peer->RegisterHandler(CL_POST_CONTROL, VariantTypeId<ControlPacketVector>(), CreateDelegate(&TankClient::ClControl, this));
	_peer->RegisterHandler(CL_POST_PLAYER_READY, VariantTypeId<PlayerReady>(), CreateDelegate(&TankClient::ClPlayerReady, this));
	_peer->RegisterHandler(CL_POST_STARTGAME, VariantTypeId<bool>(), CreateDelegate(&TankClient::ClStartGame, this));
	_peer->RegisterHandler(CL_POST_ADDBOT, VariantTypeId<BotDesc>(), CreateDelegate(&TankClient::ClAddBot, this));
	_peer->RegisterHandler(CL_POST_PLAYERINFO, VariantTypeId<PlayerDescEx>(), CreateDelegate(&TankClient::ClSetPlayerInfo, this));
	_peer->RegisterHandler(CL_POST_LEADING, VariantTypeId<float>(), CreateDelegate(&TankClient::ClLeading, this));
	_peer->RegisterHandler(CL_POST_YOUARELAST, VariantTypeId<bool>(), CreateDelegate(&TankClient::ClYouAreLast, this));
	_peer->RegisterHandler(CL_POST_PLAYERLEFT, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerLeft, this));
	_peer->RegisterHandler(CL_POST_PLAYERBACK, VariantTypeId<unsigned short>(), CreateDelegate(&TankClient::ClPlayerBack, this));
	_peer->RegisterHandler(CL_POST_SNAPSHOT_REQUEST, VariantTypeId<int>(), CreateDelegate(&TankClient::ClSnapshotRequest, this));
	_peer->RegisterHandler(CL_POST_SNAPSHOT_CHUNK, VariantTypeId<SnapshotChunk>(), CreateDelegate(&TankClient::ClSnapshotChunk, this));
	_peer->RegisterHandler(CL_POST_RESYNC, VariantTypeId<int>(), CreateDelegate(&TankClient::ClResync, this));
	_peer->RegisterHandler(CL_POST_BALANCE, VariantTypeId<BalanceList>(), CreateDelegate(&TankClient::ClBalance, this));

	if( int err = _peer->Connect(&addr) )
	{
		OnDisconnect(NULL, err);
	}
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

void TankClient::ShutDown()
{
	if( _peer )
	{
		_peer->Close();
		_peer = NULL;
	}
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
	else if( _peer )
		_peer->Post(SV_POST_CONTROL, Variant(cp));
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
	pStats->bytesPending = _peer->GetPending();
	if( _hasCtrl )
	{
		pStats->bytesPending += 10;
	}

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

	if( 0 != memcmp(gi.exeVer, g_md5.bytes, 16) )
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
	_gameStarted = true;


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

	const PlayerDescEx &pde = arg.Value<PlayerDescEx>();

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

	if( eventPlayersUpdate )
	{
		INVOKE(eventPlayersUpdate) ();
	}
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
	const BotDesc &bd = arg.Value<BotDesc>();
	GC_PlayerAI *ai = new GC_PlayerAI();

	ai->SetClass(bd.pd.cls);
	ai->SetNick(bd.pd.nick);
	ai->SetSkin(bd.pd.skin);
	ai->SetTeam(bd.pd.team);
	ai->SetLevel(std::max(0U, std::min(AI_MAX_LEVEL, bd.level)));
	ai->UpdateSkin();
	TRACE("cl: bot '%s' added (team %d, class '%s', skin '%s', level %u)", bd.pd.nick.c_str(), bd.pd.team, bd.pd.cls.c_str(), bd.pd.skin.c_str(), bd.level);

	if( eventPlayersUpdate )
	{
		INVOKE(eventPlayersUpdate) ();
	}
}

void TankClient::ClControl(Peer *from, int task, const Variant &arg)
{
	if( !_gameStarted || _hasCtrl )
	{
		ProtocolError("unexpected frame");
		return;
	}

	// Level::Step applies one packet to every human player
	size_t humans = 0;
	FOREACH( g_level->GetList(LIST_players), GC_Player, p )
	{
		if( !p->IsKilled() && dynamic_cast<GC_PlayerHuman *>(p) )
			++humans;
	}
	if( arg.Value<ControlPacketVector>().size() != humans )
	{
		ProtocolError("frame size does not match the number of players");
		return;
	}

	_ctrl = arg.Value<ControlPacketVector>();
	_hasCtrl = true;
	_peer->Pause();
}

void TankClient::ClLeading(Peer *from, int task, const Variant &arg)
{
	_leading = arg.Value<float>();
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
		if( _finite(list[i].value) )
			SetBalance(list[i].name, list[i].value); // unknown names are ignored
	}

	// the host keeps what he tuned (the first message is only the initial copy of his own values)
	if( g_server && _balanceReceived )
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

void TankClient::Update()
{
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

	if( _loadPending && _peer )
	{
		_loadPending = false;
		TRACE("cl: loading snapshot %d (%u bytes)", _resyncEpoch, (unsigned) _snapshot.size());
		try
		{
			g_level->LoadSnapshot(_snapshot, GetId());
		}
		catch( const std::exception &e )
		{
			TRACE("cl: could not load the snapshot - %s", e.what());
			_snapshot.clear();
			ProtocolError("bad snapshot");
			return;
		}
		_snapshot.clear();

		// the packets in flight belong to the discarded timeline
		_hasCtrl = false;
		_ctrl.clear();
		_delayedCtrl.clear();

		bool first = !_gameStarted;
		_gameStarted = true;
		_peer->Post(SV_POST_RESYNC_DONE, Variant(_resyncEpoch));
		_peer->Resume();

		if( first && eventStartGame )
		{
			INVOKE(eventStartGame) ();
		}
	}
}

void TankClient::ClYouAreLast(Peer *from, int task, const Variant &arg)
{
	_lastArrivalTick = timeGetTime();
}

bool TankClient::WasLastRecently() const
{
	return _lastArrivalTick && timeGetTime() - _lastArrivalTick < 500;
}

void TankClient::FlushDelayedControl()
{
	DWORD now = timeGetTime();
	while( !_delayedCtrl.empty() && (int) (now - _delayedCtrl.front().first) >= 0 )
	{
		if( _peer )
			_peer->Post(SV_POST_CONTROL, Variant(_delayedCtrl.front().second));
		_delayedCtrl.pop_front();
	}
}

bool TankClient::RecvControl(ControlPacketVector &result)
{
	if( !_delayedCtrl.empty() )
		FlushDelayedControl();
	if( !_hasCtrl && _peer )
	{
		_peer->Resume();
	}
	if( _hasCtrl )
	{
		result.swap(_ctrl);
		_hasCtrl = false;
		return true;
	}
	return false;
}


///////////////////////////////////////////////////////////////////////////////
// end of file
