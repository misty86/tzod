// globals.cpp

#include "stdafx.h"
#include "globals.h"

#include "Level.h"
#include "fs/FileSystem.h"
#include "sound/MusicPlayer.h"
#include "network/TankClient.h"
#include "network/TankServer.h"

MD5 g_md5;

ENVIRONMENT g_env;
CmdLineOptions g_cmdline;

CSoundManager   *g_soundManager;
CSound          *g_pSounds[SND_COUNT];

AppBase     *g_app;
IRender     *g_render;
UI::LayoutManager  *g_gui;
TankServer  *g_server;
TankClient  *g_client;

TextureManager *g_texman;

Level          *g_level;
SafePtr<MusicPlayer>     g_music;
SafePtr<FS::FileSystem>  g_fs;

static std::vector<TankClient *> s_deadClients;
static std::vector<TankServer *> s_deadServers;

void DestroyNetworkGame()
{
	if( g_client )
	{
		g_client->ShutDown();
		s_deadClients.push_back(g_client);
		g_client = NULL;
	}
	if( g_server )
	{
		g_server->ShutDown();
		s_deadServers.push_back(g_server);
		g_server = NULL;
	}
}

void UpdateNetwork()
{
	for( size_t i = 0; i < s_deadClients.size(); ++i )
		delete s_deadClients[i];
	s_deadClients.clear();
	for( size_t i = 0; i < s_deadServers.size(); ++i )
		delete s_deadServers[i];
	s_deadServers.clear();

	if( g_client )
		g_client->Update(); // may hand a snapshot to g_server
	if( g_server )
		g_server->Update();
}

// end of file
