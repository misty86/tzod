// LevelSave.cpp
//
// The world on disk and over the network: saved games, network snapshots (a player returns),
// the checksum compared between peers, and map files (import and export).

#include "stdafx.h"

#include "pluto.h"

#include "Level.h"
#include "macros.h"
#include "functions.h"
#include "script.h"
#include "DefaultCamera.h"

#include "core/debug.h"
#include "core/Profiler.h"

#include "config/Config.h"
#include "config/Language.h"

#include "network/TankClient.h"
#include "network/TankServer.h"

#include "video/RenderBase.h"
#include "video/TextureManager.h" // for ThemeManager

#include "fs/FileSystem.h"
#include "fs/SaveFile.h"
#include "fs/MapFile.h"

#include "ui/GuiManager.h"
#include "ui/gui_desktop.h"
#include "ui/gui.h"
#include "ui/gui_widgets.h"

#include "gc/GameClasses.h"
#include "gc/RigidBodyDinamic.h"
#include "gc/Player.h"
#include "gc/Vehicle.h"
#include "gc/Weapons.h"
#include "gc/Sound.h"
#include "gc/Camera.h"

//#ifdef _DEBUG
#include "gc/ai.h"
//#endif

// The final junction marker distinguishes the new layout from old saves.
// Restore match-only values after the entire object graph has been loaded.
static void SerializeBattleState(Level &level, SaveFile &f)
{
	for (auto &drop : level.drops)
	{
		f.Serialize(drop.pos);
		f.Serialize(drop.landing);
		f.Serialize(drop.open);
	}
	f.Serialize(level._limitHit);
	FOREACH(level.GetList(LIST_players), GC_Player, player)
	{
		if (player->IsKilled()) continue;
		f.Serialize(player->battleResult);
		// Earlier 300-tile layouts did not store personal drop sightings.
		if (level._sx >= 350*CELL_SIZE)
		{
			// Keep the snapshot layout compatible with saves made before the flag.
			constexpr unsigned flagBit = 1u << 31;
			unsigned bits = player->checkedDrops | (player->controlsBattleFlag ? flagBit : 0u);
			f.Serialize(bits);
			if (f.loading())
			{
				player->checkedDrops = bits & ~flagBit;
				player->controlsBattleFlag = (bits & flagBit) != 0;
			}
		}
		if (auto *tank = player->GetVehicle())
		{
			for (int &ammo : tank->battleAmmo) f.Serialize(ammo);
			f.Serialize(tank->battleDamage);
			f.Serialize(tank->battleArmor);
			f.Serialize(tank->battleSpeed);
		}
	}
	FOREACH(level.GetList(LIST_pickups), GC_Pickup, item)
		if (!item->IsKilled())
			if (auto *gun = dynamic_cast<GC_Weapon*>(item)) f.Serialize(gun->battlePack);
}



///////////////////////////////////////////////////////////////////////////////

// the save format changed in the network edition (seed, absent players, pointer ids)
#define SAVE_VERSION 0x1515 // 0x1515: lights and sounds are not saved

void Level::Unserialize(const char *fileName)
{
	TRACE("Loading saved game from file '%s'...", fileName);
	SafePtr<FS::Stream> stream(g_fs->Open(fileName, FS::ModeRead)->QueryStream());
	Unserialize(stream, false, 0);
}

static void HashBytes(DWORD &h, const void *data, size_t size)
{
	for( size_t i = 0; i < size; ++i )
		h = (h ^ ((const unsigned char *) data)[i]) * 16777619; // FNV-1a
}

DWORD Level::GetChecksum() const
{
	// the random sequence diverges as soon as anything random differs; the tanks catch the rest
	DWORD h = 2166136261;
	HashBytes(h, &_seed, sizeof(_seed));
	FOREACH( GetList(LIST_players), GC_Player, p )
	{
		if( p->IsKilled() ) continue;
		int score = p->GetScore();
		HashBytes(h, &score, sizeof(score));
		if (p->controlsBattleFlag) HashBytes(h, &p->controlsBattleFlag, sizeof(p->controlsBattleFlag));
		if( GC_Vehicle *v = p->GetVehicle() )
		{
			float state[] = { v->GetPos().x, v->GetPos().y, v->GetDirection().x, v->GetDirection().y, v->GetHealth() };
			HashBytes(h, state, sizeof(state));
		}
	}
	return h;
}

void Level::SaveSnapshot(std::vector<char> &result)
{
	SafePtr<FS::MemoryStream> stream(new FS::MemoryStream());
	Serialize(SafePtr<FS::Stream>(stream), true);
	result = stream->GetData();
}

void Level::LoadSnapshot(const std::vector<char> &data, unsigned short localId)
{
	int netLatency = _scheduler.GetNetLatency(); // a property of the connection, not of the world
	Clear();
	_scheduler.RestoreNetLatency(netLatency);

	SafePtr<FS::MemoryStream> stream(new FS::MemoryStream(data));
	Unserialize(SafePtr<FS::Stream>(stream), true, localId);

	// Cameras belong to the local players of the peer that made the snapshot.
	FOREACH_SAFE( GetList(LIST_cameras), GC_Camera, camera )
	{
		if( !camera->IsKilled() )
			camera->Kill();
	}
	FOREACH( GetList(LIST_players), GC_Player, player )
	{
		if( GC_PlayerLocal *local = dynamic_cast<GC_PlayerLocal *>(player) )
		{
			if( local->IsKilled() ) continue;
			new GC_Camera(WrapRawPtr(local));
			const string_t &profile = g_conf.cl_playerinfo.profile.Get();
			if( profile.empty() )
				local->SelectFreeProfile();
			else
				local->SetProfile(profile);
		}
	}
	GC_Camera::UpdateLayout();
}

void Level::Unserialize(const SafePtr<FS::Stream> &stream, bool snapshot, unsigned short localId)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	SetEditorMode(false);

	SaveFile f(stream, true);

	bool result = true;
	try
	{
		SaveHeader sh;
		stream->Read(&sh, sizeof(SaveHeader));

		if( SAVE_VERSION != sh.dwVersion )
			throw std::runtime_error("invalid version");

		_gameType = sh.dwGameType;
		_seed = sh.seed;
#ifdef NETWORK_DEBUG
		_frame = sh.frame;
		_checksum = sh.checksum;
#endif

		g_conf.sv_timelimit.SetFloat(sh.timelimit);
		g_conf.sv_fraglimit.SetInt(sh.fraglimit);
		g_conf.sv_nightmode.Set(sh.nightmode);

		_time = sh.time;
		Resize(sh.width, sh.height);


		// fill pointers cache
		for(;;)
		{
			ObjectType type;
			f.Serialize(type);
			if( INVALID_OBJECT_TYPE == type )
			{
				break;
			}
			if( snapshot && (GC_PlayerLocal::GetTypeStatic() == type || GC_PlayerRemote::GetTypeStatic() == type) )
			{
				// both classes have the same layout; the network id decides which one this peer needs
				unsigned short id;
				f.Serialize(id);
				type = (id == localId) ? GC_PlayerLocal::GetTypeStatic() : GC_PlayerRemote::GetTypeStatic();
			}
			GC_Object *obj = GC_Object::Create(type);
			if( !obj )
				throw std::runtime_error("invalid object type");
			f.RegPointer(obj);
		}

		// read objects contents in the same order as pointers
		std::vector<GC_Object *> loaded;
		for( ObjectList::iterator it = GetList(LIST_objects).begin(); it != GetList(LIST_objects).end(); ++it )
		{
			if( !(*it)->IsKilled() ) // workaround to avoid dead garbage
			{
				(*it)->Serialize(f);
				loaded.push_back(*it);
			}
		}

		if (IsBattleRoyale() && FindObject("battle_final")) SerializeBattleState(*this, f);
		if( HasTeamRounds() )
		{
			f.Serialize(bridges);
			// Old fortress saves held a single-round match and no reset script.
			if( IsFortressMap() && sh.fraglimit >= 0 )
			{
				g_conf.sv_fraglimit.SetInt(-1);
				if( bridges.blue == 0 && bridges.red == 0 && bridges.winner != 0 )
					(bridges.winner == FortressDefenders ? bridges.blue : bridges.red) = 1;
			}
			_limitHit = bridges.Finished(GetRoundWinLimit());
		}

		// the lights and sounds were not saved; they are made after everything is loaded
		for( size_t i = 0; i < loaded.size(); ++i )
		{
			if( !loaded[i]->IsKilled() )
				loaded[i]->RestoreEffects();
		}


		//
		// restore lua user environment
		//

		struct ReadHelper
		{
			static const char* r(lua_State *L, void* data, size_t *sz)
			{
				static char buf[1];
				try
				{
					reinterpret_cast<FS::Stream*>(data)->Read(buf, sizeof(buf));
					*sz = sizeof(buf);
				}
				catch( const std::exception &e )
				{
					*sz = 0;
					luaL_error(L, "[file read] %s", e.what());
				}
				return buf;
			}
			static int read_user(lua_State *L)
			{
				void *ud = lua_touserdata(L, 1);
				lua_settop(L, 0);
				lua_newtable(g_env.L);       // permanent objects
				lua_pushstring(L, "any_id_12345");
				lua_getfield(L, LUA_REGISTRYINDEX, "restore_ptr");
				lua_settable(L, -3);
				pluto_unpersist(L, &r, ud);
				lua_setglobal(L, "user");    // unpersisted object
				return 0;
			}
			static int read_queue(lua_State *L)
			{
				void *ud = lua_touserdata(L, 1);
				lua_settop(L, 0);
				lua_newtable(g_env.L);       // permanent objects
				pluto_unpersist(L, &r, ud);
				lua_getglobal(L, "pushcmd");
				assert(LUA_TFUNCTION == lua_type(L, -1));
				lua_pushvalue(L, -2);
				lua_setupvalue(L, -2, 1);    // unpersisted object
				return 0;
			}
			static int restore_ptr(lua_State *L)
			{
				assert(1 == lua_gettop(L));
				size_t id = (size_t) lua_touserdata(L, 1);
				SaveFile *f = (SaveFile *) lua_touserdata(L, lua_upvalueindex(1));
				assert(f);
				GC_Object *obj;
				try
				{
					obj = id ? f->RestorePointer(id) : NULL;
				}
				catch( const std::exception &e )
				{
					return luaL_error(L, "%s", e.what());
				}
				luaT_pushobject(L, obj);
				return 1;
			}
		};
		lua_pushlightuserdata(g_env.L, &f);
		lua_pushcclosure(g_env.L, &ReadHelper::restore_ptr, 1);
		lua_setfield(g_env.L, LUA_REGISTRYINDEX, "restore_ptr");
		if( lua_cpcall(g_env.L, &ReadHelper::read_user, GetRawPtr(stream)) )
		{
			std::string err = "[pluto read user] ";
			err += lua_tostring(g_env.L, -1);
			lua_pop(g_env.L, 1);
			throw std::runtime_error(err);
		}
		if( lua_cpcall(g_env.L, &ReadHelper::read_queue, GetRawPtr(stream)) )
		{
			std::string err = "[pluto read queue] ";
			err += lua_tostring(g_env.L, -1);
			lua_pop(g_env.L, 1);
			throw std::runtime_error(err);
		}

		// apply the theme
		_infoTheme = sh.theme;
		BuildSnowMap();
		_ThemeManager::Inst().ApplyTheme(_ThemeManager::Inst().FindTheme(sh.theme));

		// update skins
		FOREACH( GetList(LIST_players), GC_Player, pPlayer )
		{
			pPlayer->UpdateSkin();
		}

		GC_Camera::UpdateLayout();
	}
	catch( const std::runtime_error& )
	{
		Clear();
		throw;
	}
}

void Level::Serialize(const char *fileName)
{
	struct PauseGuard // the game is unpaused even when saving throws
	{
		PauseGuard() { PauseGame(true); }
		~PauseGuard() { PauseGame(false); }
	} pauseGuard;

	TRACE("Saving game to file '%s'...", fileName);

	SafePtr<FS::Stream> stream(g_fs->Open(fileName, FS::ModeWrite)->QueryStream());
	Serialize(stream, false);
}

void Level::Serialize(const SafePtr<FS::Stream> &stream, bool snapshot)
{
	assert(IsSafeMode());

	SaveFile f(stream, false);

	SaveHeader sh = {0};
	strncpy(sh.theme, _infoTheme.c_str(), sizeof(sh.theme) - 1);
	sh.dwVersion    = SAVE_VERSION;
	sh.seed         = _seed;
#ifdef NETWORK_DEBUG
	sh.frame        = _frame;
	sh.checksum     = _checksum;
#endif
	sh.dwGameType   = _gameType;
	sh.fraglimit    = g_conf.sv_fraglimit.GetInt();
	sh.timelimit    = g_conf.sv_timelimit.GetFloat();
	sh.nightmode    = g_conf.sv_nightmode.Get();
	sh.time         = _time;
	sh.width        = (int) _sx / CELL_SIZE;
	sh.height       = (int) _sy / CELL_SIZE;

	stream->Write(&sh, sizeof(SaveHeader));


	//
	// pointers to game objects; effects are not saved: particles (two thirds of the objects in a
	// battle), lights and sounds; the owners of lights and sounds make them again (RestoreEffects)
	//

	for( ObjectList::iterator it = GetList(LIST_objects).begin(); it != GetList(LIST_objects).end(); ++it )
	{
		GC_Object *object(*it);
		if( !object->IsKilled() && !object->IsEffect() )
		{
			ObjectType type = object->GetType();
			stream->Write(&type, sizeof(type));
			if( snapshot && (GC_PlayerLocal::GetTypeStatic() == type || GC_PlayerRemote::GetTypeStatic() == type) )
			{
				unsigned short id = static_cast<GC_Player *>(object)->GetNetworkID();
				stream->Write(&id, sizeof(id));
			}
			f.RegPointer(object);
		}
	}
	ObjectType terminator(INVALID_OBJECT_TYPE);
	f.Serialize(terminator);


	//
	// write objects contents in the same order as pointers
	//

	for( ObjectList::iterator it = GetList(LIST_objects).begin(); it != GetList(LIST_objects).end(); ++it )
	{
		GC_Object *object = *it;
		if( !object->IsKilled() && !object->IsEffect() )
		{
			object->Serialize(f);
		}
	}


	if( HasTeamRounds() ) f.Serialize(bridges);
	if (IsBattleRoyale() && FindObject("battle_final")) SerializeBattleState(*this, f);

	//
	// write lua user environment
	//

	struct WriteHelper
	{
		static int w(lua_State *L, const void* p, size_t sz, void* ud)
		{
			try
			{
				reinterpret_cast<SaveFile*>(ud)->GetStream()->Write(p, sz);
			}
			catch( const std::exception &e )
			{
				return luaL_error(L, "[file write] %s", e.what());
			}
			return 0;
		}
		static int write_user(lua_State *L)
		{
			void *ud = lua_touserdata(L, 1);
			lua_settop(L, 0);
			lua_newtable(g_env.L);       // permanent objects
			lua_getfield(L, LUA_REGISTRYINDEX, "restore_ptr");
			lua_pushstring(L, "any_id_12345");
			lua_settable(L, -3);
			lua_getglobal(L, "user");    // object to persist
			pluto_persist(L, &w, ud);
			return 0;
		}
		static int write_queue(lua_State *L)
		{
			void *ud = lua_touserdata(L, 1);
			lua_settop(L, 0);
			lua_newtable(g_env.L);       // permanent objects
			lua_getglobal(L, "pushcmd");
			assert(LUA_TFUNCTION == lua_type(L, -1));
			lua_getupvalue(L, -1, 1);    // object to persist
			lua_remove(L, -2);
			pluto_persist(L, &w, ud);
			return 0;
		}
	};
	lua_newuserdata(g_env.L, 0); // placeholder for restore_ptr
	lua_setfield(g_env.L, LUA_REGISTRYINDEX, "restore_ptr");
	if( lua_cpcall(g_env.L, &WriteHelper::write_user, &f) )
	{
		std::string err = "[pluto write user] ";
		err += lua_tostring(g_env.L, -1);
		lua_pop(g_env.L, 1);
		throw std::runtime_error(err);
	}
	if( lua_cpcall(g_env.L, &WriteHelper::write_queue, &f) )
	{
		std::string err = "[pluto write queue] ";
		err += lua_tostring(g_env.L, -1);
		lua_pop(g_env.L, 1);
		throw std::runtime_error(err);
	}
	lua_pushnil(g_env.L); // remove the placeholder
	lua_setfield(g_env.L, LUA_REGISTRYINDEX, "restore_ptr");
}

void Level::Import(const SafePtr<FS::Stream> &s, const unsigned long *matchSeed)
{
	assert(IsEmpty());
	assert(IsSafeMode());

	MapFile file(s, false);

	int width, height;
	if( !file.getMapAttribute("width", width) ||
		!file.getMapAttribute("height", height) )
	{
		throw std::runtime_error("unknown map size");
	}

	file.getMapAttribute("theme", _infoTheme);
	_ThemeManager::Inst().ApplyTheme(_ThemeManager::Inst().FindTheme(_infoTheme));

	file.getMapAttribute("author",   _infoAuthor);
	file.getMapAttribute("desc",     _infoDesc);
	file.getMapAttribute("link-url", _infoUrl);
	file.getMapAttribute("e-mail",   _infoEmail);
	file.getMapAttribute("on_init",  _infoOnInit);

	Resize(width, height);

	while( file.NextObject() )
	{
		float x = 0;
		float y = 0;
		file.getObjectAttribute("x", x);
		file.getObjectAttribute("y", y);
		ObjectType type = ObjectTypes::GetTypeByName(file.GetCurrentClassName().c_str());
		if( INVALID_OBJECT_TYPE == type ) continue;
		GC_Object *object = ObjectTypes::GetTypeInfo(type).Create(x, y);
		object->MapExchange(file);
	}
	GC_Camera::UpdateLayout();

	if( matchSeed && !script_exec(g_env.L, _infoOnInit.c_str(), matchSeed) )
	{
		Clear();
		throw std::runtime_error("init script error");
	}
}

void Level::Export(const SafePtr<FS::Stream> &s)
{
	assert(!IsEmpty());
	assert(IsSafeMode());

	MapFile file(s, true);

	//
	// map info
	//

	file.setMapAttribute("type", "deathmatch");

	std::ostringstream str;
	str << VERSION;
	file.setMapAttribute("version", str.str());

	file.setMapAttribute("width",  (int) _sx / CELL_SIZE);
	file.setMapAttribute("height", (int) _sy / CELL_SIZE);

	file.setMapAttribute("author",   _infoAuthor);
	file.setMapAttribute("desc",     _infoDesc);
	file.setMapAttribute("link-url", _infoUrl);
	file.setMapAttribute("e-mail",   _infoEmail);

	file.setMapAttribute("theme",    _infoTheme);

	file.setMapAttribute("on_init",  _infoOnInit);
	if( HasTeamRounds() ) file.setMapAttribute("round_based", 1);

	// objects
	FOREACH( GetList(LIST_objects), GC_Object, object )
	{
		if( object->IsKilled() ) continue;
		if( ObjectTypes::IsRegistered(object->GetType()) )
		{
			file.BeginObject(ObjectTypes::GetTypeName(object->GetType()));
			object->MapExchange(file);
			file.WriteCurrentObject();
		}
	}
}

///////////////////////////////////////////////////////////////////////////////
// end of file
