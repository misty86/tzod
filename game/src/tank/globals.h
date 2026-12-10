// globals.h

#pragma once

// forward declarations
struct IRender;

class TextureManager;
class CSoundManager;
class CSound;
class MusicPlayer;
class Level;
class ConsoleBuffer;
class TankServer;
class TankClient;
class AppBase;

namespace UI
{
	class LayoutManager;
}

namespace FS
{
	class FileSystem;
}

struct GAMEOPTIONS;
struct ENVIRONMENT;

#include "SoundTemplates.h" // FIXME!

// ------------------------

extern CSound *g_pSounds[SND_COUNT];

extern IRender         *g_render;
extern TextureManager  *g_texman;
extern CSoundManager   *g_soundManager;
extern UI::LayoutManager  *g_gui;
extern Level           *g_level;
extern TankServer      *g_server;
extern TankClient      *g_client;

// Closes the network game (g_client and g_server). Safe to call from network callbacks:
// the objects are only shut down here and deleted by the next UpdateNetwork().
void DestroyNetworkGame();
// Called by the main loop outside of any network callback.
void UpdateNetwork();
extern AppBase         *g_app;

extern SafePtr<MusicPlayer>     g_music;
extern SafePtr<FS::FileSystem>  g_fs;


///////////////////////////////////////////////////////////////////////////////

struct InputState
{
	bool  _keys[300];
	int   mouse_x;
	int   mouse_y;
	int   mouse_wheel;
	bool  bLButtonState;
	bool  bRButtonState;
	bool  bMButtonState;
	bool IsKeyPressed(int code)
	{
		if( code > 0 && code < sizeof(_keys) / sizeof(_keys[0]) )
		{
			return _keys[code];
		}
		return false;
	}
};


struct ENVIRONMENT
{
	InputState envInputs;

	lua_State *L;            // handle to the script engine

	int       pause;
	bool      hideCursor;    // the crosshair is drawn at the mouse instead of the Windows cursor

	int       nNeedCursor;   // счетчик контроллеров, которым нужен курсор
	bool      minimized;     // признак свернутости главного окна.

	HWND      hMainWnd;      // handle to main application window
};

extern ENVIRONMENT g_env;

// options parsed from the command line (see WinMain)
struct CmdLineOptions
{
	std::string log;        // --log <file>        log file name, default log.txt
	std::string config;     // --config <file>     config file name, default config.cfg
	std::string hostMap;    // --host <map>        start a server on the map and join it
	std::string joinAddr;   // --join <addr[:port]> connect to a server
	int autoReady;          // --autoready <n>     press Ready once <n> players are in the lobby
	int bots;               // --bots <n>          add <n> bots after joining the lobby (host side test aid)
	int botsAfter;          // --botsafter <n>     add the bots only once <n> humans are in the lobby
	float delay;            // --delay <s>         apply --host/--join after <s> seconds of intro instead of at once
	bool autoDrive;         // --autodrive         hold the W key down (test aid)
	bool minimized;         // --minimized         start with the window minimized, not taking the focus (tests)
	int fakeLag;            // --fakelag <ms>      delay outgoing control packets (test aid)
	int fakeLoss;           // --fakeloss <percent> drop received UDP datagrams (test aid)
	std::string record;     // --record <file>     write what the server sends to this client (see TankClient::StartReplay)
	std::string replay;     // --replay <file>     play a recording back without a network, compare the world checksums, exit
};

extern CmdLineOptions g_cmdline;

///////////////////////////////////////////////////////////////////////////////

struct MD5
{
	unsigned char bytes[16];
};

extern MD5 g_md5; // md5 digest of the main executable


// end of file
