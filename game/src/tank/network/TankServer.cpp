// TankServer.cpp

#include "stdafx.h"

#include "core/debug.h"
#include "core/Application.h"

#include "config/Config.h"
#include "config/Language.h"

#include "TankServer.h"
#include "ServerFunctions.h"
#include "ClientFunctions.h"

#include "LobbyClient.h"

#include "functions.h"

///////////////////////////////////////////////////////////////////////////////

// WaitForMultipleObjects in the main loop handles at most 64 events
static const size_t MAX_CLIENTS     = 16;
static const size_t MAX_NICK_LENGTH = 32;
static const size_t MAX_NAME_LENGTH = 64;  // skin and class names
static const size_t MAX_CHAT_LENGTH = 256;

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

///////////////////////////////////////////////////////////////////////////////

PeerServer::PeerServer(SOCKET s_)
  : Peer(s_)
  , ctrlValid(false)
  , ready(false)
  , descValid(false)
  , dead(false)
  , id(-1)
  , svlatency(0)
{
}

///////////////////////////////////////////////////////////////////////////////

TankServer::TankServer(const GameInfo &info, const SafePtr<LobbyClient> &announcer)
  : _nextFreeId(0x1000)
  , _connectedCount(0)
  , _frameReadyCount(0)
  , _gameStarted(false)
  , _shutDown(false)
  , _gameInfo(info)
  , _announcer(announcer)
{
	g_app->InitNetwork();

	_socketListen.Attach(socket(PF_INET, SOCK_STREAM, 0));
	if( INVALID_SOCKET == _socketListen )
	{
		throw std::runtime_error("sv: Unable to create socket");
	}

	sockaddr_in addr = {0};
	addr.sin_addr.s_addr = INADDR_ANY;
	addr.sin_port        = htons(g_conf.sv_port.GetInt());
	addr.sin_family      = AF_INET;

	if( bind(_socketListen, (sockaddr *) &addr, sizeof(sockaddr_in)) )
	{
		int err = WSAGetLastError();
		_socketListen.Close();
		throw std::runtime_error(std::string("[sv] Unable to bind socket - ") + StrFromErr(err));
	}

	if( listen(_socketListen, SOMAXCONN) )
	{
		int err = WSAGetLastError();
		_socketListen.Close();
		throw std::runtime_error(std::string("[sv] Listen call failed - ") + StrFromErr(err));
	}

	if( _socketListen.SetEvents(FD_ACCEPT) )
	{
		int err = WSAGetLastError();
		_socketListen.Close();
		throw std::runtime_error(std::string("[sv] Unable to select event - ") + StrFromErr(err));
	}

	_socketListen.SetCallback(CreateDelegate(&TankServer::OnListenerEvent, this));

	if( _announcer )
	{
		_announcer->AnnounceHost(g_conf.sv_port.GetInt());
	}

	TRACE("Server is online!");
}

TankServer::~TankServer(void)
{
	ShutDown();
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

	if( INVALID_SOCKET != _socketListen )
	{
		_socketListen.Close();
	}

	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		(*it)->Close();
	}
}

void TankServer::Update()
{
	while( !_dead.empty() && !_shutDown )
	{
		SafePtr<PeerServer> who = _dead.front();
		_dead.pop_front();
		RemoveClient(who);
	}
}

void TankServer::OnListenerEvent()
{
	WSANETWORKEVENTS ne = {0};
	if( _socketListen.EnumNetworkEvents(&ne) )
	{
		TRACE("sv: EnumNetworkEvents error 0x%08x", WSAGetLastError());
		return;
	}

	if( !(ne.lNetworkEvents & FD_ACCEPT) )
	{
		return;
	}

	if( 0 != ne.iErrorCode[FD_ACCEPT_BIT] )
	{
		TRACE("sv: accept error 0x%08x", ne.iErrorCode[FD_ACCEPT_BIT]);
		return;
	}


	SOCKET s = accept(_socketListen, NULL, NULL);
	if( INVALID_SOCKET == s )
	{
		TRACE("sv: accept call returned error 0x%08x", WSAGetLastError());
		return;
	}


	TRACE("sv: Client connected");


	//
	// Add new client
	//

	SafePtr<PeerServer> peer;
	try
	{
		peer = WrapRawPtr(new PeerServer(s));
	}
	catch( const std::exception &e )
	{
		TRACE("sv: %s", e.what());
		return;
	}
	_clients.push_back(peer);
	PeerServer &cl = *GetRawPtr(peer);

	cl.RegisterHandler(SV_POST_TEXTMESSAGE, VariantTypeId<std::string>(), CreateDelegate(&TankServer::SvTextMessage, this));
	cl.RegisterHandler(SV_POST_CONTROL, VariantTypeId<ControlPacket>(), CreateDelegate(&TankServer::SvControl, this));
	cl.RegisterHandler(SV_POST_PLAYERREADY, VariantTypeId<bool>(), CreateDelegate(&TankServer::SvPlayerReady, this));
	cl.RegisterHandler(SV_POST_ADDBOT, VariantTypeId<BotDesc>(), CreateDelegate(&TankServer::SvAddBot, this));
	cl.RegisterHandler(SV_POST_PLAYERINFO, VariantTypeId<PlayerDesc>(), CreateDelegate(&TankServer::SvPlayerInfo, this));

	cl.descValid = false;
	cl.ready = false;
	cl.id = ++_nextFreeId;
	cl.eventDisconnect.bind(&TankServer::OnDisconnect, this);

	if( _clients.size() > MAX_CLIENTS )
	{
		Reject(&cl, g_lang.net_msg_server_full.Get());
		return;
	}

	// send server info
	cl.Post(CL_POST_GAMEINFO, Variant(_gameInfo));

	// send new client ID
	cl.Post(CL_POST_SETID, Variant(cl.id));
}

void TankServer::Reject(PeerServer *who, const std::string &reason)
{
	TRACE("sv: client %u rejected: %s", who->id, reason.c_str());
	who->Post(CL_POST_ERRORMESSAGE, Variant(reason));
	if( !who->dead )
	{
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

void TankServer::OnDisconnect(Peer *who_, int err)
{
	// Called from inside the peer's event handler, possibly while one of our loops over
	// _clients is running further up the stack. The client is removed later by Update().
	assert(dynamic_cast<PeerServer*>(who_));
	PeerServer *who = static_cast<PeerServer*>(who_);
	TRACE("sv: client %u disconnected (%d)", who->id, err);

	if( !who->dead )
	{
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
}

void TankServer::RemoveClient(const SafePtr<PeerServer> &who)
{
	if( who->descValid )
	{
		for( std::vector<PostType>::iterator it = _players.begin(); it != _players.end(); ++it )
		{
			if( CL_POST_PLAYERINFO == it->first && it->second.Value<PlayerDescEx>().id == who->id )
			{
				_players.erase(it);
				break;
			}
		}

		who->descValid = false;
		--_connectedCount;
		if( who->ctrlValid )
		{
			--_frameReadyCount;
		}

		// Remote calls are processed between frames in stream order, so every peer removes
		// the player at the same frame: right before the first frame without his packet.
		Variant arg(who->id);
		for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
		{
			if( who != *it && !(*it)->dead )
			{
				(*it)->Post(CL_POST_PLAYERQUIT, arg);
			}
		}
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
		if( _connectedCount > 0 && _frameReadyCount == _connectedCount )
		{
			SendFrame(); // everybody else is waiting for the frame the leaver did not complete
		}
	}
	else
	{
		CheckAllReady(); // the leaver may have been the only one not ready
	}
}

void TankServer::SendFrame()
{
	assert(_frameReadyCount == _connectedCount);


	//
	// collect control packets from all connected clients
	//

	Variant arg;
	arg.ChangeType(VariantTypeId<ControlPacketVector>());
	ControlPacketVector &ctrl = arg.Value<ControlPacketVector>();
	ctrl.resize(_connectedCount);

	// Every peer applies the packets to its human players in player creation order, which is the
	// order of the CL_POST_PLAYERINFO posts in _players. The old code used the reversed accept order
	// of _clients, so with two players each one drove the other's tank.
	int i = 0;
	for( std::vector<PostType>::iterator pit = _players.begin(); pit != _players.end(); ++pit )
	{
		if( CL_POST_PLAYERINFO != pit->first ) continue;
		unsigned short id = pit->second.Value<PlayerDescEx>().id;
		PeerList::iterator it = _clients.begin();
		for( ; it != _clients.end(); ++it )
		{
			if( (*it)->descValid && (*it)->id == id ) break;
		}
		assert(it != _clients.end());
		if( it == _clients.end() ) continue;
		const ControlPacket &cp = (*it)->ctrl;
		assert(i < _connectedCount);
		ctrl[i++] = cp;

#ifdef NETWORK_DEBUG
		std::pair<FrameToCSMap::iterator, bool> ib = _frame2cs.insert(FrameToCSMap::value_type(cp.frame, cp.checksum));
		if( !ib.second && ib.first->second != cp.checksum )
		{
			TRACE("sv: sync error detected at frame %u!", cp.frame);
			char buf[256];
			wsprintf(buf, "sync error at frame %u: 0x%x 0x%x", cp.frame, ib.first->second, cp.checksum);
			MessageBox(g_env.hMainWnd, buf, TXT_VERSION, MB_ICONERROR);
			ExitProcess(-1);
		}
#endif
	}


	//
	// broadcast control
	//

	for( PeerList::iterator it1 = _clients.begin(); it1 != _clients.end(); it1++ )
	{
		if( (*it1)->descValid )
		{
			(*it1)->Post(CL_POST_CONTROL, arg);
		}
	}


	//
	// remove control packet from clients' queue
	//

	_frameReadyCount = 0;
	for( PeerList::iterator it = _clients.begin(); it != _clients.end(); ++it )
	{
		if( (*it)->descValid )
		{
			assert((*it)->ctrlValid);
			if( (*it)->svlatency < g_conf.sv_latency.GetInt() )
			{
				TRACE("sv: extra packet added");
				++(*it)->svlatency;
				++_frameReadyCount;
				if( _frameReadyCount == _connectedCount )
				{
					SendFrame();
				}
			}
			else
			{
				(*it)->ctrlValid = false;
				(*it)->Resume();
			}
		}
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
	PeerServer *who = static_cast<PeerServer *>(from);
	if( !_gameStarted || !who->descValid || who->dead || who->ctrlValid )
	{
		TRACE("sv: unexpected control packet from %u", who->id);
		return;
	}

	if( who->svlatency > g_conf.sv_latency.GetInt() )
	{
		TRACE("sv: extra packet skipped");
		--who->svlatency;
	}
	else
	{
		who->ctrlValid = true;
		who->ctrl = arg.Value<ControlPacket>();
		who->Pause();

		++_frameReadyCount;
		if( _frameReadyCount == _connectedCount )
		{
			if( _connectedCount > 1 )
				who->Post(CL_POST_YOUARELAST, Variant(true)); // everybody else was waiting for this player
			SendFrame();
			assert(!_connectedCount || _frameReadyCount != _connectedCount);
			// The 1.51 "boost" that scaled each client's game speed by this statistic diverged as soon as
			// a client kept a reserve of packets (cl_latency > 0) and froze the game. Now the clients only
			// learn how often they were ahead and use it to trim their input delay (Level::AutoLatency).
			for( PeerList::const_iterator it = _clients.begin(); it != _clients.end(); ++it )
			{
				if( (*it)->descValid )
				{
					(*it)->leading.Push((*it)->GetPending() > 0);
					(*it)->Post(CL_POST_LEADING, Variant((float) (*it)->leading.Count() / (float) (*it)->leading.GetCapacity()));
				}
			}
		}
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

void TankServer::SvAddBot(Peer *from, int task, const Variant &arg)
{
	PeerServer *who = static_cast<PeerServer *>(from);
	if( _gameStarted || !who->descValid )
		return; // a bot added in the middle of the game would appear at different frames on different peers

	Variant bot(arg);
	BotDesc &bd = bot.Value<BotDesc>();
	SanitizePlayerDesc(bd.pd);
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
	if( who->dead )
		return;

	PlayerDesc desc = arg.Value<PlayerDesc>();
	SanitizePlayerDesc(desc);

	if( !who->descValid )
	{
		if( _gameStarted )
		{
			Reject(who, g_lang.net_msg_game_in_progress.Get());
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
// end of file
