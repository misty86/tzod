// CommonTypes.h

#pragma once

#include "Variant.h"

#define MAX_SRVNAME 16

struct GameInfo
{
	char exeVer[16];
	char mapVer[16];
	unsigned long seed;
	char  cMapName[MAX_PATH];
	char  cServerName[MAX_SRVNAME];
	short server_fps;
	//	short latency;
	short timelimit;
	short fraglimit;
	bool  nightmode;
	bool  inProgress; // the game has started: only a player who left can return
};

VARIANT_DECLARE_TYPE(GameInfo);

///////////////////////////////////////////////////////////////////////////////

// a piece of a level snapshot (Level::SaveSnapshot); a remote call carries at most 64K
struct SnapshotChunk
{
	std::vector<char> data;
};

VARIANT_DECLARE_TYPE(SnapshotChunk);

///////////////////////////////////////////////////////////////////////////////

// gameplay balance (Balance.h): the host's values, sent to every peer
struct BalanceEntry
{
	std::string name;
	float value;
};
typedef std::vector<BalanceEntry> BalanceList;

VARIANT_DECLARE_TYPE(BalanceEntry);
VARIANT_DECLARE_TYPE(BalanceList);

///////////////////////////////////////////////////////////////////////////////

struct PlayerDesc
{
	std::string nick;
	std::string skin;
	std::string cls;
	unsigned int team;
};

VARIANT_DECLARE_TYPE(PlayerDesc);

///////////////////////////////////////////////////////////////////////////////

struct BotDesc
{
	PlayerDesc pd;
	unsigned int level;
};

VARIANT_DECLARE_TYPE(BotDesc);

///////////////////////////////////////////////////////////////////////////////

struct PlayerDescEx
{
	PlayerDesc pd;
	unsigned short id;
};

VARIANT_DECLARE_TYPE(PlayerDescEx);

///////////////////////////////////////////////////////////////////////////////

struct PlayerReady
{
	unsigned short id;
	bool ready;
};

VARIANT_DECLARE_TYPE(PlayerReady);

// Keep the original creation order, including manually added bots. A tank
// eliminated in Battle Royale is still a connected player in the next match.
struct RestartSlot
{
	PlayerDescEx player;
	int botLevel; // -1 for a human
	bool absent;
};
struct MapRestart
{
	int epoch;
	unsigned long seed;
	BalanceList balance;
	std::vector<RestartSlot> slots;
};
VARIANT_DECLARE_TYPE(MapRestart);

// end of file
