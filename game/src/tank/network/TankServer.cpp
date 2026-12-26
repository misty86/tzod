// TankServer.cpp

#include "stdafx.h"

#include "core/debug.h"
#include "core/Application.h"

#include "config/Config.h"
#include "config/Language.h"

#include "TankServer.h"
#include "TankClient.h"
#include "ServerFunctions.h"
#include "ClientFunctions.h"

#include "LobbyClient.h"

#include "functions.h"
#include "Level.h"
#include "TeamSkins.h"
#include "video/RenderBase.h"

///////////////////////////////////////////////////////////////////////////////

static const size_t MAX_CLIENTS     = 16;
static const size_t MAX_NICK_LENGTH = 32;
static const size_t MAX_NAME_LENGTH = 64;  // skin and class names
static const size_t MAX_CHAT_LENGTH = 256;
static const size_t SNAPSHOT_CHUNK  = 16384; // compressed it must stay below the 64K entity limit
static const DWORD  RESYNC_TIMEOUT  = 20000; // ms
static const DWORD  DESYNC_RESYNC_INTERVAL = 10000; // ms; a desync found sooner waits, it does not go away by itself
static const size_t REPEATED_FRAMES = 8;     // frames repeated in every unreliable bundle
static const unsigned int MAX_AHEAD = 1000;  // a client cannot send packets further ahead than this
static const DWORD  FIRST_FRAME_WAIT = 1000; // ms; the first frame of a timeline waits for everybody's packet
static const double MAX_CLOCK_LAG   = 250;   // ms; the frames the host itself was late with are not sent in a burst

// strings from the network: no control characters (they break the config file and the console), bounded length
static std::string Sanitize(const std::string &src, size_t maxLength)
{
	std::string result;
	for( size_t i = 0; i < src.size() && result.size() < maxLength; ++i )
	{
		if( (unsigned char) src[i] >= 0x20 )
			result.push_back(src[i]);
	}
	return result;
}

static void SanitizePlayerDesc(PlayerDesc &pd)
{
	pd.nick = Sanitize(pd.nick, MAX_NICK_LENGTH);
	pd.skin = Sanitize(pd.skin, MAX_NAME_LENGTH);
	pd.cls  = Sanitize(pd.cls, MAX_NAME_LENGTH);
	if( pd.nick.empty() )
		pd.nick = "player";
}

static std::string Format(const std::string &fmt, const std::string &arg)
{
	char buf[256];
	_snprintf_s(buf, _TRUNCATE, fmt.c_str(), arg.c_str());
	return buf;
}

///////////////////////////////////////////////////////////////////////////////

PeerServer::PeerServer(NetHost *host, ENetPeer *peer)
  : Peer(host, peer)
  , ready(false)
  , descValid(false)
  , dead(false)
  , returning(false)
  , resyncDone(false)
  , id(-1)
  , reserveMin(INT_MAX)
  , lastRecvTick(0)
{
}

///////////////////////////////////////////////////////////////////////////////

TankServer::TankServer(const GameInfo &info, const SafePtr<LobbyClient> &announcer)
  : _nextFreeId(0x1000)
  , _connectedCount(0)
  , _framesSent(0)
  , _eventsSent(0)
  , _nextFrameTime(0)
  , _timelineStart(0)
  , _gameStarted(false)
  , _shutDown(false)
  , _resync(false)
  , _resyncEpoch(0)
  , _resyncStart(0)
  , _returningId(0)
  , _balanceChangedDuringResync(false)
  , _lastDesyncResync(0)
  , _gameInfo(info)
  , _announcer(announcer)
{
	g_app->InitNetwork();

	// throws if the UDP port is taken
	_host.reset(new NetHost((unsigned short) g_conf.sv_port.GetInt(), MAX_CLIENTS + 1));
	_host->eventConnect.bind(&TankServer::OnConnect, this);

	size_t count;
	const BalanceVar *vars = GetBalanceVars(&count);
	for( size_t i = 0; i < count; ++i )
	{
		BalanceEntry e = { vars[i].name, *vars[i].value };
		_balance.push_back(e);
	}
	// The simulation must use the same screen on all clients and in replays.
	const int w = g_render->GetWidth() > 0 ? g_render->GetWidth() : g_conf.r_width.GetInt();
	const int h = g_render->GetHeight() > 0 ? g_render->GetHeight() : g_conf.r_height.GetInt();
	_balance.push_back({"bot_view_width", static_cast<float>(w)});
	_balance.push_back({"bot_view_height", static_cast<float>(h)});

	if( _announcer )
	{
		_announcer->AnnounceHost(g_conf.sv_port.GetInt());
	}

	TRACE("Server is online (UDP port %d)", g_conf.sv_port.GetInt());
}

TankServer::~TankServer(void)
{
	ShutDown();
	_clients.clear();
	_dead.clear();
	_host.reset();
	TRACE("sv: Server destroyed");
}

void TankServer::ShutDown()
{
	if( _shutDown )
		return;
	_shutDown = true;

	TRACE("Server is shutting down");

	if( _announcer )
	{
		_announcer->Cancel();
	}

	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		(*it)->Close();
	}
	_host->ShutDown();
}

bool TankServer::IsHostClient(const PeerServer *peer) const
{
	// the host's own TankClient lives in this process; it is never kicked and makes the snapshots
	return g_client && g_client->GetId() == peer->id;
}

const PlayerDescEx* TankServer::FindPlayerInfo(unsigned short id) const
{
	for( size_t i = 0; i < _players.size(); ++i )
	{
		if( CL_POST_PLAYERINFO == _players[i].first && _players[i].second.Value<PlayerDescEx>().id == id )
			return &_players[i].second.Value<PlayerDescEx>();
	}
	return NULL;
}

void TankServer::Update()
{
	if( _shutDown )
		return;

	_host->Service(); // ENet resends lost datagrams and pings from here

	while( !_dead.empty() )
	{
		SafePtr<PeerServer> who = _dead.front();
		_dead.pop_front();
		RemoveClient(who);
	}

	if( !_gameStarted )
		return;

	DWORD now = timeGetTime();
	if( _resync )
	{
		// a peer that cannot load the snapshot must not stop the game forever
		if( now - _resyncStart > RESYNC_TIMEOUT )
		{
			for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
			{
				if( ((*it)->descValid || (*it)->returning) && !(*it)->resyncDone && !(*it)->dead && !IsHostClient(GetRawPtr(*it)) )
					Kick(GetRawPtr(*it), "resync timeout");
			}
			_resyncStart = now;
		}
	}
	else if( !g_level->_limitHit )
	{
		// The results screen stops simulation and input. ENet still services
		// connections above, so waiting here must not trigger the input timeout.
		SendFrames();

		// A player whose connection silently died (a VPN hiccup) would drive with his last
		// packet repeated forever; drop him so that he can return.
		if( g_conf.sv_timeout.GetInt() > 0 )
		{
			DWORD timeout = (DWORD) g_conf.sv_timeout.GetInt() * 1000;
			for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
			{
				if( (*it)->descValid && !(*it)->dead && !IsHostClient(GetRawPtr(*it)) &&
				    now - __max((*it)->lastRecvTick, _timelineStart) > timeout )
				{
					BroadcastTextMessage(Format(g_lang.net_msg_player_timeout.Get(), (*it)->desc.nick));
					Kick(GetRawPtr(*it), "not responding");
				}
			}
		}
	}
}

void TankServer::StartTimeline()
{
	_timelineStart = timeGetTime();
	_nextFrameTime = _timelineStart;
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		(*it)->reserveMin = INT_MAX;
}

void TankServer::SendFrames()
{
	if( _resync || _shutDown || 0 == _connectedCount )
		return;

	DWORD now = timeGetTime();
	if( 0 == _framesSent )
	{
		// The first frame waits a little for everybody: the packets for it leave the clients
		// when they get the start, and without them the game would start with repeated empty ones.
		bool all = true;
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
			all = all && (!(*it)->descValid || (*it)->pending.count(0));
		if( !all && now - _timelineStart < FIRST_FRAME_WAIT )
			return;
		_nextFrameTime = now;
	}

	double frameMs = 1000.0 / __max(1.0f, g_conf.sv_fps.GetFloat());
	if( (double) now - _nextFrameTime > MAX_CLOCK_LAG )
		_nextFrameTime = (double) now - frameMs; // the host itself stood still; do not send a burst
	while( (double) now >= _nextFrameTime && !_resync && !_shutDown && _connectedCount > 0 )
	{
		SendFrame();
		_nextFrameTime += frameMs;
	}
}

void TankServer::SendFrame()
{
	unsigned int f = _framesSent;
	FrameMsg frame;
	frame.epoch = _resyncEpoch;
	frame.index = f;
	frame.eventsBefore = _eventsSent;

	// Every peer applies the packets to its human players in player creation order, which is
	// the order of the CL_POST_PLAYERINFO posts in _players.
	for( std::vector<PostType>::iterator pit = _players.begin(); pit != _players.end(); ++pit )
	{
		if( CL_POST_PLAYERINFO != pit->first ) continue;
		unsigned short id = pit->second.Value<PlayerDescEx>().id;

		if( _absentIds.count(id) )
		{
			ControlPacket empty;
			frame.ctrl.push_back(empty);
			continue;
		}

		PeerList::iterator it = _clients.begin();
		for( ; it != _clients.end(); ++it )
		{
			if( (*it)->descValid && (*it)->id == id ) break;
		}
		assert(it != _clients.end());
		if( it == _clients.end() ) continue;
		PeerServer *who = GetRawPtr(*it);

		std::map<unsigned int, ControlPacket>::iterator cpit = who->pending.find(f);
		bool fresh = who->pending.end() != cpit;
		if( fresh )
		{
			who->lastCtrl = cpit->second;
			who->pending.erase(cpit);
		}
		// else late: the player keeps doing what he did; his own client corrects its prediction
		frame.ctrl.push_back(who->lastCtrl);

		// the reserve: how many of his next packets are already here
		int reserve = -1;
		if( fresh )
		{
			reserve = 0;
			while( who->pending.count(f + 1 + reserve) )
				++reserve;
		}
		who->reserveMin = __min(who->reserveMin, reserve);
		who->leading.Push(fresh);

#ifdef NETWORK_DEBUG
		if( fresh ) // a repeated packet carries the frame number and checksum of another frame
		{
			const ControlPacket &cp = who->lastCtrl;
			std::pair<FrameToCSMap::iterator, bool> ib = _frame2cs.insert(FrameToCSMap::value_type(cp.frame, cp.checksum));
			if( !ib.second && ib.first->second != cp.checksum )
			{
				TRACE("sv: sync error detected at frame %u!", cp.frame);
				char buf[256];
				wsprintf(buf, "sync error at frame %u: 0x%x 0x%x", cp.frame, ib.first->second, cp.checksum);
				MessageBox(g_env.hMainWnd, buf, TXT_VERSION, MB_ICONERROR);
				ExitProcess(-1);
			}
		}
#endif
	}

	++_framesSent;
	_recentFrames.push_back(frame);
	while( _recentFrames.size() > REPEATED_FRAMES )
		_recentFrames.pop_front();

	// reliably (it gets there however bad the connection is) and in the bundle of the last
	// frames (a lost datagram is covered by the next bundle, no need to wait for the resend)
	Variant reliable;
	reliable.ChangeType(VariantTypeId<FrameBundle>());
	reliable.Value<FrameBundle>().push_back(frame);
	Variant bundle;
	bundle.ChangeType(VariantTypeId<FrameBundle>());
	bundle.Value<FrameBundle>().assign(_recentFrames.begin(), _recentFrames.end());
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
		{
			(*it)->Post(CL_POST_CONTROL, reliable);
			(*it)->PostUnreliable(CL_POST_CONTROL, bundle);
		}
	}

	// Once a second every peer learns its smallest reserve: the clients set their input
	// delay by it (StepScheduler::OnReserveReport). -1 means that some of its packets came too late.
	unsigned int reportEvery = (unsigned int) __max(1, g_conf.sv_fps.GetInt());
	if( 0 == _framesSent % reportEvery )
	{
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		{
			if( (*it)->descValid && INT_MAX != (*it)->reserveMin )
			{
				(*it)->Post(CL_POST_LEADING, Variant((float) (*it)->reserveMin));
				(*it)->reserveMin = INT_MAX;
			}
		}
	}
}

void TankServer::OnConnect(ENetPeer *enetPeer)
{
	TRACE("sv: Client connected");

	SafePtr<PeerServer> peer = WrapRawPtr(new PeerServer(_host.get(), enetPeer));
	_clients.push_back(peer);
	PeerServer &cl = *GetRawPtr(peer);

	cl.RegisterHandler(SV_POST_TEXTMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankServer::SvTextMessage, this));
	cl.RegisterHandler(SV_POST_CONTROL, VariantTypeId<ControlBundle>(), CreateDelegate(&TankServer::SvControl, this));
	cl.RegisterHandler(SV_POST_PLAYERREADY, VariantTypeId<bool>(), CreateDelegate(&TankServer::SvPlayerReady, this));
	cl.RegisterHandler(SV_POST_ADDBOT, VariantTypeId<BotDesc>(), CreateDelegate(&TankServer::SvAddBot, this));
	cl.RegisterHandler(SV_POST_PLAYERINFO, VariantTypeId<PlayerDesc>(), CreateDelegate(&TankServer::SvPlayerInfo, this));
	cl.RegisterHandler(SV_POST_RESYNC_DONE, VariantTypeId<int>(), CreateDelegate(&TankServer::SvResyncDone, this));
	cl.RegisterHandler(SV_POST_CHECKSUM, VariantTypeId<WorldChecksum>(), CreateDelegate(&TankServer::SvChecksum, this));

	cl.descValid = false;
	cl.ready = false;
	cl.id = ++_nextFreeId;
	cl.eventDisconnect.bind(&TankServer::OnDisconnect, this);

	if( _clients.size() > MAX_CLIENTS )
	{
		Reject(&cl, g_lang.net_msg_server_full.Get());
		return;
	}

	// the balance goes first: the map loaded on game info creates weapons that read it
	cl.Post(CL_POST_BALANCE, Variant(_balance));

	// send server info
	_gameInfo.inProgress = _gameStarted;
	cl.Post(CL_POST_GAMEINFO, Variant(_gameInfo));

	// send new client ID
	cl.Post(CL_POST_SETID, Variant(cl.id));
}

void TankServer::Reject(PeerServer *who, const std::string &reason)
{
	TRACE("sv: client %u rejected: %s", who->id, reason.c_str());
	who->Post(CL_POST_ERRORMESSAGE, Variant(reason));
	Kick(who, "rejected");
}

void TankServer::Kick(PeerServer *who, const char *reason)
{
	if( who->dead )
		return;
	TRACE("sv: client %u disconnected by the server: %s", who->id, reason);
	who->dead = true;
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( GetRawPtr(*it) == who )
		{
			_dead.push_back(*it);
			break;
		}
	}
}

void TankServer::BroadcastTextMessage(const std::string &msg)
{
	Variant broadcast(msg);
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( !(*it)->dead )
			(*it)->Post(CL_POST_TEXTMESSAGE, broadcast);
	}
}

void TankServer::BroadcastEvent(int func, const Variant &arg)
{
	// Frames may overtake reliable messages (they also come in the unreliable bundles), so the
	// event says before which frame it applies and every frame says how many events came before it.
	EventStamp stamp = { _framesSent, true };
	Variant stampArg(stamp);
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid && !(*it)->dead )
		{
			(*it)->Post(CL_POST_EVENT, stampArg);
			(*it)->Post(func, arg);
		}
	}
	++_eventsSent;
}

void TankServer::OnDisconnect(Peer *who_, int err)
{
	// Called from inside the peer's event handler, possibly while one of our loops over
	// _clients is running further up the stack. The client is removed later by Update().
	assert(dynamic_cast<PeerServer*>(who_));
	PeerServer *who = static_cast<PeerServer*>(who_);
	TRACE("sv: client %u disconnected (%d)", who->id, err);
	Kick(who, "connection closed");
}

void TankServer::RemoveClient(const SafePtr<PeerServer> &who)
{
	bool wasReturning = who->returning && who->id == _returningId;

	if( who->descValid )
	{
		who->descValid = false;
		--_connectedCount;

		Variant arg(who->id);
		if( _gameStarted )
		{
			// The slot stays: the frames get an empty packet for it and the player may return.
			_absentIds.insert(who->id);
			if( _resync )
				_leftDuringResync.push_back(who->id); // the counters start over with the snapshot
			else
				BroadcastEvent(CL_POST_PLAYERLEFT, arg);
		}
		else
		{
			for( std::vector<PostType>::iterator it = _players.begin(); it != _players.end(); ++it )
			{
				if( CL_POST_PLAYERINFO == it->first && it->second.Value<PlayerDescEx>().id == who->id )
				{
					_players.erase(it);
					break;
				}
			}
			for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
			{
				if( who != *it && !(*it)->dead )
					(*it)->Post(CL_POST_PLAYERQUIT, arg);
			}
		}
	}

	if( wasReturning )
	{
		TRACE("sv: the returning player %u is gone", who->id);
		_returningId = 0; // the slot stays absent
	}

	who->Close();
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it) == who )
		{
			_clients.erase(it);
			break;
		}
	}

	if( _gameStarted )
	{
		if( _resync )
			CheckResyncComplete(); // the leaver may have been the last one loading
	}
	else
	{
		CheckAllReady(); // the leaver may have been the only one not ready
	}
}

std::string TankServer::GetStats() const
{
	std::stringstream s;
	for( PeerList::const_iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
		{
			s << (*it)->desc.nick << ":" << (*it)->leading.Count() << " ";
		}
	}
	return s.str();
}

void TankServer::SvTextMessage(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( !who->descValid )
		return;
	std::string text = Sanitize(arg.Value<std::string>(), MAX_CHAT_LENGTH);
	if( text.empty() )
		return;
	std::stringstream msg;
	msg << "<" << who->desc.nick << "> " << text;
	BroadcastTextMessage(msg.str());
}

void TankServer::SvControl(Peer *from, int task, const Variant &arg)
{
	// comes reliably (one packet) and unreliably (the last few again); duplicates are ignored
	PeerServer *who = static_cast<PeerServer *>(from);
	const ControlBundle &b = arg.Value<ControlBundle>();
	if( !_gameStarted || !who->descValid || who->dead || b.epoch != _resyncEpoch )
		return; // before the start or from the timeline before the last resync

	// a packet for a frame already sent is too late and is dropped; the frame got the previous one
	who->lastRecvTick = timeGetTime();
	for( size_t i = 0; i < b.packets.size(); ++i )
	{
		unsigned int seq = b.seq + (unsigned int) i;
		if( seq >= _framesSent && seq < _framesSent + MAX_AHEAD && !who->pending.count(seq) )
			who->pending[seq] = b.packets[i];
	}
}

void TankServer::SvPlayerReady(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( _gameStarted || !who->descValid )
		return;

	who->ready = arg.Value<bool>();

	PlayerReady reply = { who->id, who->ready };
	Variant broadcast(reply);
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
			(*it)->Post(CL_POST_PLAYER_READY, broadcast);
	}

	CheckAllReady();
}

void TankServer::CheckAllReady()
{
	if( _gameStarted || 0 == _connectedCount )
		return;

	// only the players that have joined the lobby count; a connection that never
	// introduced itself does not block the start
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid && !(*it)->ready )
			return;
	}

	_gameStarted = true;
	_framesSent = 0;
	_eventsSent = 0;
	StartTimeline();
	if( _announcer )
	{
		_announcer->Cancel();
	}
	BroadcastTextMessage(g_lang.net_msg_starting_game.Get());
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
			(*it)->Post(CL_POST_STARTGAME, Variant(true));
	}
}

// Resolve simultaneous selections on the host before broadcasting them.
void TankServer::AssignTeamSkin(PlayerDesc &desc, unsigned short editingId) const
{
	if( desc.team >= MAX_TEAMS ) desc.team = 0;
	if( !desc.team ) return;
	TeamSkins skins;
	for( const auto &post : _players )
	{
		if( post.first == CL_POST_PLAYERINFO )
		{
			const auto &player = post.second.Value<PlayerDescEx>();
			if( player.id != editingId ) skins.Reserve(player.pd.team, player.pd.skin);
		}
		else if( post.first == CL_POST_ADDBOT )
		{
			const auto &bot = post.second.Value<BotDesc>();
			skins.Reserve(bot.pd.team, bot.pd.skin);
		}
	}
	desc.skin = skins.Reserve(desc.team, desc.skin);
}

void TankServer::SvAddBot(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( _gameStarted || !who->descValid )
		return; // a bot added in the middle of the game would appear at different frames on different peers
	if( _players.size() >= (size_t)g_level->MapPlayerLimit() )
		return;

	Variant bot(arg);
	BotDesc &bd = bot.Value<BotDesc>();
	SanitizePlayerDesc(bd.pd);
	AssignTeamSkin(bd.pd);
	TRACE("sv: bot '%s' added by %u", bd.pd.nick.c_str(), who->id);
	PostType post(CL_POST_ADDBOT, bot);
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
			(*it)->Post(post.first, post.second);
	}
	_players.push_back(post);
}

void TankServer::SvPlayerInfo(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( who->dead || who->returning )
		return;

	PlayerDesc desc = arg.Value<PlayerDesc>();
	SanitizePlayerDesc(desc);
	if( !_gameStarted )
		AssignTeamSkin(desc, who->id);

	if( !who->descValid )
	{
		if( _gameStarted )
		{
			// only a player who left can come back, into his own slot
			unsigned short slot = 0;
			if( !_resync )
			{
				for( std::set<unsigned short>::const_iterator it = _absentIds.begin(); it != _absentIds.end(); ++it )
				{
					const PlayerDescEx *pde = FindPlayerInfo(*it);
					if( pde && pde->pd.nick == desc.nick )
					{
						slot = *it;
						break;
					}
				}
			}
			if( !slot )
			{
				Reject(who, g_lang.net_msg_game_in_progress.Get());
				return;
			}
			who->id = slot;
			who->desc = FindPlayerInfo(slot)->pd;
			who->Post(CL_POST_SETID, Variant(slot));
			BeginResync(who);
			return;
		}

		if( _connectedCount >= g_level->MapPlayerLimit() )
		{
			Reject(who, g_lang.net_msg_server_full.Get());
			return;
		}
		who->desc = desc;

		//
		// tell newly connected player about other players
		//

		for( size_t i = 0; i < _players.size(); ++i )
		{
			who->Post(_players[i].first, _players[i].second);
		}

		// and who of them is ready
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		{
			if( (*it)->descValid && (*it)->ready )
			{
				PlayerReady pr = { (*it)->id, true };
				who->Post(CL_POST_PLAYER_READY, Variant(pr));
			}
		}

		who->descValid = true;
		++_connectedCount;


		//
		// tell other players about newly connected player
		//

		PlayerDescEx pde;
		pde.pd = who->desc;
		pde.id = who->id;
		PostType post(CL_POST_PLAYERINFO, Variant(pde));
		_players.push_back(post);
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		{
			if( (*it)->descValid )
				(*it)->Post(post.first, post.second);
		}
	}
	else
	{
		if( _gameStarted )
			return; // the players are fixed once the game has started

		who->desc = desc;
		for( size_t i = 0; i < _players.size(); ++i )
		{
			if( CL_POST_PLAYERINFO == _players[i].first &&
			    who->id == _players[i].second.Value<PlayerDescEx>().id )
			{
				// update info in player list
				_players[i].second.Value<PlayerDescEx>().pd = who->desc;

				// send changed info to other players
				for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
				{
					if( (*it)->descValid )
						(*it)->Post(CL_POST_PLAYERINFO, _players[i].second);
				}
				break;
			}
		}
	}
}

///////////////////////////////////////////////////////////////////////////////
// resynchronization
//
// A returning player needs the current state of the world. Every peer, the host included,
// loads the same snapshot and the game continues from it:
//   1. no more frames; a new epoch starts, packets of the old one are dropped;
//   2. the host's own client saves its level when it has applied the last frame sent
//      (CL_POST_SNAPSHOT_REQUEST is stamped with that frame);
//   3. the snapshot goes to everybody, followed by CL_POST_RESYNC;
//   4. each peer loads it, answers SV_POST_RESYNC_DONE and starts sending packets from 0;
//   5. when everybody is done, the player is back and the frames continue from 0.

void TankServer::BeginResync(PeerServer *returning)
{
	PeerServer *host = NULL;
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid && IsHostClient(GetRawPtr(*it)) )
			host = GetRawPtr(*it);
	}
	if( !host )
	{
		if( returning )
			Reject(returning, g_lang.net_msg_game_in_progress.Get());
		return;
	}

	if( returning )
	{
		TRACE("sv: player %u '%s' returns; resync %d", returning->id, returning->desc.nick.c_str(), _resyncEpoch + 1);
		returning->returning = true;
		_returningId = returning->id;
		BroadcastTextMessage(Format(g_lang.net_msg_player_returning.Get(), returning->desc.nick));
	}
	else
	{
		TRACE("sv: desync; resync %d", _resyncEpoch + 1);
		BroadcastTextMessage(g_lang.net_msg_desync.Get());
	}
	// the snapshot is taken after the last frame sent
	EventStamp stamp = { _framesSent, false };
	host->Post(CL_POST_EVENT, Variant(stamp));
	host->Post(CL_POST_SNAPSHOT_REQUEST, Variant(_resyncEpoch + 1));
	BeginNewEpoch();
}

bool TankServer::RestartMap()
{
	if( !_gameStarted || _shutDown || _resync || !g_client || !g_client->IsInOnlineGame() )
		return false;

	BeginNewEpoch();
	_restarting = true;
	MapRestart restart = { _resyncEpoch, _gameInfo.seed + (unsigned long)_resyncEpoch, _balance };
	for( const auto &post : _players )
	{
		if( post.first == CL_POST_ADDBOT )
		{
			const auto &bot = post.second.Value<BotDesc>();
			restart.slots.push_back({ {bot.pd, 0}, (int)bot.level, false });
		}
		else
		{
			const auto &player = post.second.Value<PlayerDescEx>();
			restart.slots.push_back({ player, -1, _absentIds.count(player.id) != 0 });
		}
	}
	TRACE("sv: restarting map, epoch %d, %d connected", _resyncEpoch, _connectedCount);
	Variant message(restart);
	for( auto &client : _clients )
		if( client->descValid && !client->dead )
			client->Post(CL_POST_RESTART, message);
	return true;
}

void TankServer::BeginNewEpoch()
{
	_resync = true;
	_resyncStart = timeGetTime();
	_checksums.clear();
#ifdef NETWORK_DEBUG
	_frame2cs.clear();
#endif
	// a new timeline: frames, events and control packets count from 0 again
	++_resyncEpoch;
	_framesSent = 0;
	_eventsSent = 0;
	_recentFrames.clear();
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		(*it)->pending.clear();
		(*it)->lastCtrl = ControlPacket();
		(*it)->resyncDone = false;
	}
}

void TankServer::OnSnapshot(int epoch, const std::vector<char> &data)
{
	if( !_resync || epoch != _resyncEpoch || _shutDown )
		return;

	TRACE("sv: snapshot %d: %u bytes", epoch, (unsigned) data.size());

	Variant balance(_balance); // the returning player may have missed a change made while connecting
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( ((*it)->descValid || (*it)->returning) && !(*it)->dead )
		{
			(*it)->Post(CL_POST_BALANCE, balance);
			for( size_t offset = 0; offset < data.size(); offset += SNAPSHOT_CHUNK )
			{
				Variant chunk;
				chunk.ChangeType(VariantTypeId<SnapshotChunk>());
				size_t size = __min(SNAPSHOT_CHUNK, data.size() - offset);
				chunk.Value<SnapshotChunk>().data.assign(data.begin() + offset, data.begin() + offset + size);
				(*it)->Post(CL_POST_SNAPSHOT_CHUNK, chunk);
			}
			(*it)->Post(CL_POST_RESYNC, Variant(epoch));
		}
	}
	_balanceChangedDuringResync = false; // the snapshot carried the latest values
}

void TankServer::ChangeBalance(const std::string &name, float value)
{
	BalanceList change;
	for( size_t i = 0; i < _balance.size(); ++i )
	{
		if( _balance[i].name == name )
		{
			_balance[i].value = value;
			change.push_back(_balance[i]);
		}
	}
	if( change.empty() )
		return;

	if( _resync )
		_balanceChangedDuringResync = true; // sent with the snapshot or right after the resync
	else
		BroadcastEvent(CL_POST_BALANCE, Variant(change)); // the host's own client applies it too
}

void TankServer::SvChecksum(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	const WorldChecksum &cs = arg.Value<WorldChecksum>();
	if( !_gameStarted || _resync || !who->descValid || who->dead || cs.epoch != _resyncEpoch || cs.frame > _framesSent )
		return; // stale, or a frame nobody has yet

	std::map<unsigned int, DWORD>::iterator it = _checksums.find(cs.frame);
	if( _checksums.end() == it )
	{
		_checksums[cs.frame] = cs.value;
		while( _checksums.size() > 64 )
			_checksums.erase(_checksums.begin());
	}
	else if( it->second != cs.value )
	{
		// A real desync shows again in the next checksums, so a pause between resyncs only delays
		// the repair; it keeps a broken or cheating client from freezing the game all the time.
		if( _lastDesyncResync && timeGetTime() - _lastDesyncResync < DESYNC_RESYNC_INTERVAL )
			return;
		// who is right does not matter: everybody loads the host's world
		TRACE("sv: checksums differ at frame %u (client %u)", cs.frame, who->id);
		_lastDesyncResync = timeGetTime();
		BeginResync(NULL);
	}
}

void TankServer::SvResyncDone(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( !_resync || arg.Value<int>() != _resyncEpoch || who->dead || who->resyncDone )
		return;

	who->resyncDone = true;
	if( who->returning )
	{
		// from now on his packets count; the frames wait for them once everybody is done
		who->returning = false;
		who->descValid = true;
		++_connectedCount;
	}
	CheckResyncComplete();
}

void TankServer::CheckResyncComplete()
{
	if( !_resync )
		return;

	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( ((*it)->descValid || (*it)->returning) && !(*it)->dead && !(*it)->resyncDone )
			return;
	}

	TRACE("sv: resync %d complete", _resyncEpoch);
	_resync = false;

	// what happened during the resync, before the first frame of the new timeline
	for( size_t i = 0; i < _leftDuringResync.size(); ++i )
		BroadcastEvent(CL_POST_PLAYERLEFT, Variant(_leftDuringResync[i]));
	_leftDuringResync.clear();
	if( _balanceChangedDuringResync )
	{
		_balanceChangedDuringResync = false;
		BroadcastEvent(CL_POST_BALANCE, Variant(_balance));
	}

	if( _restarting )
	{
		_restarting = false;
		TRACE("sv: map restarted, epoch %d, %d connected", _resyncEpoch, _connectedCount);
		BroadcastTextMessage("Карта запущена заново");
	}
	else if( _returningId )
	{
		bool present = false;
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		{
			if( (*it)->descValid && (*it)->id == _returningId )
				present = true;
		}
		if( present )
		{
			_absentIds.erase(_returningId);
			BroadcastEvent(CL_POST_PLAYERBACK, Variant(_returningId));
		}
		_returningId = 0;
	}
	else
	{
		BroadcastTextMessage(g_lang.net_msg_resync_done.Get()); // PLAYERBACK says it otherwise
	}

	StartTimeline();
	SendFrames();
}

///////////////////////////////////////////////////////////////////////////////
// end of file
