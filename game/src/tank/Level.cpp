// Level.cpp
////////////////////////////////////////////////////////////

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
#include "gc/Sound.h"
#include "gc/Camera.h"

//#ifdef _DEBUG
#include "gc/ai.h"
//#endif

static CounterBase counterSteps("Steps", "Steps");
static CounterBase counterDrops("Drops", "Frame drops");
static CounterBase counterTimeBuffer("TimeBuf", "Time buffer");
static CounterBase counterDt("dt", "dt, ms");
static CounterBase counterBytesPending("BytesPending", "bytes pending");
static CounterBase counterCtrlSent("CtrlSent", "Ctrl packets sent");
static CounterBase counterBytesSent("BytesSent", "Bytes sent");

////////////////////////////////////////////////////////////

unsigned long FieldCell::_sessionId;

void FieldCell::UpdateProperties()
{
	_prop = 0;
	for( int i = 0; i < _objCount; i++ )
	{
		assert(_ppObjects[i]->GetPassability() > 0);
		if( _ppObjects[i]->GetPassability() > _prop )
			_prop = _ppObjects[i]->GetPassability();
	}
}

void FieldCell::AddObject(GC_RigidBodyStatic *object)
{
	assert(object);
	assert(!object->IsKilled());
	assert(_objCount < 255);

#ifdef _DEBUG
	for( int i = 0; i < _objCount; ++i )
	{
		assert(object != _ppObjects[i]);
	}
#endif

	GC_RigidBodyStatic **tmp = new GC_RigidBodyStatic* [_objCount + 1];

	if( _ppObjects )
	{
		assert(_objCount > 0);
		memcpy(tmp, _ppObjects, sizeof(GC_RigidBodyStatic*) * _objCount);
		delete[] _ppObjects;
	}

	_ppObjects = tmp;
	_ppObjects[_objCount++] = object;

	UpdateProperties();
}

void FieldCell::RemoveObject(GC_RigidBodyStatic *object)
{
	assert(object);
	assert(_objCount > 0);

	if( std::find(_ppObjects, _ppObjects + _objCount, object) == _ppObjects + _objCount )
	{
		return; // not in this cell
	}

	if( 1 == _objCount )
	{
		assert(object == _ppObjects[0]);
		_objCount = 0;
		delete[] _ppObjects;
		_ppObjects = NULL;
	}
	else
	{
		GC_RigidBodyStatic **tmp = new GC_RigidBodyStatic* [_objCount - 1];
		int j = 0;
		for( int i = 0; i < _objCount; ++i )
		{
			if( object == _ppObjects[i] ) continue;
			tmp[j++] = _ppObjects[i];
		}
		_objCount--;
		assert(j == _objCount);
		delete[] _ppObjects;
		_ppObjects = tmp;
	}

	UpdateProperties();
}

////////////////////////////////////////////////////////////

Field::Field()
{
	_cells = NULL;
	_cx    = 0;
	_cy    = 0;

	_edgeCell._prop = 0xFF;
	_edgeCell._x    = -1;
	_edgeCell._y    = -1;
}

Field::~Field()
{
	Clear();
}

void Field::Clear()
{
	if( _cells )
	{
		for( int i = 0; i < _cy; i++ )
			delete[] _cells[i];
		delete[] _cells;
		//-----------
		_cells = NULL;
		_cx    = 0;
		_cy    = 0;
	}
	assert(0 == _cx && 0 == _cy);
}

void Field::Resize(int cx, int cy)
{
	assert(cx > 0 && cy > 0);
	Clear();
	_cx = cx;
	_cy = cy;
	_cells = new FieldCell* [_cy];
	for( int y = 0; y < _cy; y++ )
	{
		_cells[y] = new FieldCell[_cx];
		for( int x = 0; x < _cx; x++ )
		{
			(*this)(x, y)._x = x;
			(*this)(x, y)._y = y;
			if( 0 == x || 0 == y || _cx-1 == x || _cy-1 == y )
				(*this)(x, y)._prop = 0xFF;
		}
	}
	FieldCell::_sessionId = 0;
}

void Field::ProcessObject(GC_RigidBodyStatic *object, bool add)
{
	float r = object->GetRadius() / CELL_SIZE;
	vec2d p = object->GetPos() / CELL_SIZE;

	assert(r >= 0);

	int xmin = __max(0,       int(p.x - r + 0.5f));
	int xmax = __min(_cx - 1, int(p.x + r + 0.5f));
	int ymin = __max(0,       int(p.y - r + 0.5f));
	int ymax = __min(_cy - 1, int(p.y + r + 0.5f));

	for( int x = xmin; x <= xmax; x++ )
	for( int y = ymin; y <= ymax; y++ )
	{
		if( add )
		{
			(*this)(x, y).AddObject(object);
		}
		else
		{
			(*this)(x, y).RemoveObject(object);
			if( 0 == x || 0 == y || _cx-1 == x || _cy-1 == y )
				(*this)(x, y)._prop = 0xFF;
		}
	}
}

#ifdef _DEBUG
FieldCell& Field::operator() (int x, int y)
{
	assert(NULL != _cells);
	return (x >= 0 && x < _cx && y >= 0 && y < _cy) ? _cells[y][x] : _edgeCell;
}

void Field::Dump()
{
	TRACE("==== Field dump ====");

	for( int y = 0; y < _cy; y++ )
	{
		char buf[1024] = {0};
		for( int x = 0; x < _cx; x++ )
		{
			switch( (*this)(x, y).Properties() )
			{
			case 0:
				strcat(buf, " ");
				break;
			case 1:
				strcat(buf, "-");
				break;
			case 0xFF:
				strcat(buf, "#");
				break;
			}
		}
		TRACE("%s", buf);
	}

	TRACE("=== end of dump ====");
}

#endif

////////////////////////////////////////////////////////////

EditorModeListenerHelper::EditorModeListenerHelper()
{
	g_level->AddEditorModeListener(this);
}

EditorModeListenerHelper::~EditorModeListenerHelper()
{
	g_level->RemoveEditorModeListener(this);
}

////////////////////////////////////////////////////////////

// в конструкторе нельзя создавать игровые объекты
Level::Level()
  : _modeEditor(false)
  , _steps(0)
  , _time(0)
  , _timeBuffer(0)
  , _limitHit(false)
  , _frozen(false)
  , _safeMode(true)
  , _ctrlSentCount(0)
  , _netLatency(0)
  , _autoLatencyGood(0)
  , _autoLatencyCatchUp(0)
  , _playoutWait(true)
  , _autoLatencyHold(0)
  , _autoLatencyNoLower(0)
  , _locationsX(0)
  , _locationsY(0)
  , _sx(0)
  , _sy(0)
  , _seed(1)
  , _gameType(-1)
  , _serviceListener(NULL)
  , _texBack(g_texman->FindSprite("background"))
  , _texGrid(g_texman->FindSprite("grid"))
#ifdef NETWORK_DEBUG
  , _checksum(0)
  , _frame(0)
  , _dump(NULL)
#endif
{
	TRACE("Constructing the level");

	// register config handlers
	g_conf.s_volume.eventChange = std::bind(&Level::OnChangeSoundVolume, this);
	g_conf.sv_nightmode.eventChange = std::bind(&Level::OnChangeNightMode, this);
}

void Level::AddEditorModeListener(IEditorModeListener *ls)
{
	assert(!_editorModeListeners.count(ls));
	_editorModeListeners.insert(ls);
}

void Level::RemoveEditorModeListener(IEditorModeListener *ls)
{
	assert(_editorModeListeners.count(ls));
	_editorModeListeners.erase(ls);
}

bool Level::IsEmpty() const
{
	return GetList(LIST_objects).empty();
}

void Level::Resize(int X, int Y)
{
	assert(IsEmpty());


	//
	// Resize
	//

	_locationsX  = (X * CELL_SIZE / LOCATION_SIZE + ((X * CELL_SIZE) % LOCATION_SIZE != 0 ? 1 : 0));
	_locationsY  = (Y * CELL_SIZE / LOCATION_SIZE + ((Y * CELL_SIZE) % LOCATION_SIZE != 0 ? 1 : 0));
	_sx          = (float) X * CELL_SIZE;
	_sy          = (float) Y * CELL_SIZE;

	for( int i = 0; i < Z_COUNT; i++ )
		z_grids[i].resize(_locationsX, _locationsY);

	grid_rigid_s.resize(_locationsX, _locationsY);
	grid_walls.resize(_locationsX, _locationsY);
	grid_wood.resize(_locationsX, _locationsY);
	grid_water.resize(_locationsX, _locationsY);
	grid_pickup.resize(_locationsX, _locationsY);

	_field.Resize(X + 1, Y + 1);
}

void Level::Clear()
{
	assert(IsSafeMode());
	SetEditorMode(false);

	FOREACH_SAFE(GetList(LIST_objects), GC_Object, obj)
	{
		if( !obj->IsKilled() )
			obj->Kill();
	}

	// reset info
	_infoAuthor.clear();
	_infoEmail.clear();
	_infoUrl.clear();
	_infoDesc.clear();
	_infoTheme.clear();
	_infoOnInit.clear();

	// reset variables
	_ctrlSentCount = 0;
	_playoutWait = true;
	_time = 0;
	_timeBuffer = 0;
	_netLatency = __max(0, g_conf.cl_latency.GetInt());
	_autoLatencyGood = 0;
	_autoLatencyHold = 0;
	_autoLatencyNoLower = 0;
	_autoLatencyCatchUp = 0;
	_limitHit = false;
	_frozen = false;
	_gameType = -1;
#ifdef NETWORK_DEBUG
	_checksum = 0;
	_frame = 0;
	if( _dump )
	{
		fclose(_dump);
		_dump = NULL;
	}
#endif

	_abstractClient.Reset();

	// Lua userdata holds references to game objects until it is collected (see luaT_pushobject);
	// the demo bots created by init.lua stayed alive as dead entries of LIST_players otherwise
	if( g_env.L )
		lua_gc(g_env.L, LUA_GCCOLLECT, 0);
}

void Level::HitLimit()
{
	if( _limitHit )
		return; // the frag limit and the time limit can be reached in the same frame
//	PauseLocal(true);
	_limitHit = true;
	PLAY(SND_Limit, vec2d(0,0));
}

bool Level::init_emptymap(int X, int Y)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	Resize(X, Y);

	_gameType   = GT_EDITOR;

	_ThemeManager::Inst().ApplyTheme(0);

	SetEditorMode(true);

	g_conf.sv_nightmode.Set(false);

	return true;
}

bool Level::init_import_and_edit(const char *mapName)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	_gameType = GT_EDITOR;
	g_conf.sv_nightmode.Set(false);

	try
	{
		Import(g_fs->Open(mapName)->QueryStream(), false);
	}
	catch( const std::exception &e )
	{
		GetConsole().WriteLine(1, e.what());
		return false;
	}

	SetEditorMode(true);

	return true;
}

void Level::init_newdm(const SafePtr<FS::Stream> &s, unsigned long seed)
{
	assert(IsSafeMode());
	assert(IsEmpty());

	_gameType   = GT_DEATHMATCH;
	_seed       = seed;

	SetEditorMode(false);
	Import(s, true);
}

Level::~Level()
{
	assert(IsSafeMode());
	TRACE("Destroying the level");

	Clear();

	// unregister config handlers
	g_conf.s_volume.eventChange = NULL;
	g_conf.sv_nightmode.eventChange = NULL;

	assert(IsEmpty() && _garbage.empty());
	assert(!g_env.nNeedCursor);
	assert(_editorModeListeners.empty());
}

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
	int netLatency = _netLatency; // a property of the connection, not of the world
	Clear();
	_netLatency = netLatency;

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

void Level::Import(const SafePtr<FS::Stream> &s, bool execInitScript)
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
		name2type::iterator it = get_n2t().find(file.GetCurrentClassName());
		if( get_n2t().end() == it ) continue;
		GC_Object *object = get_t2i()[it->second].Create(x, y);
		object->MapExchange(file);
	}
	GC_Camera::UpdateLayout();

	if( execInitScript && !script_exec(g_env.L, _infoOnInit.c_str()) )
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

	// objects
	FOREACH( GetList(LIST_objects), GC_Object, object )
	{
		if( object->IsKilled() ) continue;
		if( IsRegistered(object->GetType()) )
		{
			file.BeginObject(GetTypeName(object->GetType()));
			object->MapExchange(file);
			file.WriteCurrentObject();
		}
	}
}

void Level::PauseSound(bool pause)
{
	FOREACH( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->Freeze(pause);
	}
}

void Level::SetEditorMode(bool editorModeEnable)
{
	if( GT_INTRO == _gameType )
	{
		return;
	}

	if( !_modeEditor ^ !editorModeEnable )
	{
		bool paused = IsGamePaused();
		_modeEditor = editorModeEnable;
		std::for_each(_editorModeListeners.begin(), _editorModeListeners.end(),
			[this](IEditorModeListener *l) { l->OnEditorModeChanged(_modeEditor); });
		if( !paused ^ !IsGamePaused() )
		{
			PauseSound(IsGamePaused());
		}
	}
}

GC_Object* Level::CreateObject(ObjectType type, float x, float y)
{
	assert(IsRegistered(type));
	return get_t2i()[type].Create(x, y);
}

GC_2dSprite* Level::PickEdObject(const vec2d &pt, int layer)
{
	for( int i = Z_COUNT; i--; )
	{
		PtrList<ObjectList> receive;
		z_grids[i].OverlapPoint(receive, pt / LOCATION_SIZE);

		PtrList<ObjectList>::iterator rit = receive.begin();
		for( ; rit != receive.end(); rit++ )
		{
			ObjectList::iterator it = (*rit)->begin();
			for( ; it != (*rit)->end(); ++it )
			{
				GC_2dSprite *object = static_cast<GC_2dSprite*>(*it);

				FRECT frect;
				object->GetGlobalRect(frect);

				if( PtInFRect(frect, pt) )
				{
					for( int i = 0; i < GetTypeCount(); ++i )
					{
						if( object->GetType() == GetTypeByIndex(i)
						    && (-1 == layer || GetTypeInfoByIndex(i).layer == layer) )
						{
							return object;
						}
					}
				}
			}
		}
	}

	return NULL;
}

int Level::net_rand()
{
	return ((_seed = _seed * 214013L + 2531011L) >> 16) & RAND_MAX;
}

float Level::net_frand(float max)
{
	return (float) net_rand() / (float) RAND_MAX * max;
}

vec2d Level::net_vrand(float len)
{
	return vec2d(net_frand(PI2)) * len;
}

bool Level::CalcOutstrip( const vec2d &fp, // fire point
                          float vp,        // speed of the projectile
                          const vec2d &tx, // target position
                          const vec2d &tv, // target velocity
                          vec2d &out_fake) // out: fake target position
{
	float vt = tv.len();

	if( vt >= vp || vt < 1e-7 )
	{
		out_fake = tx;
		return false;
	}

	float cg = tv.x / vt;
	float sg = tv.y / vt;

	float x   = (tx.x - fp.x) * cg + (tx.y - fp.y) * sg;
	float y   = (tx.y - fp.y) * cg - (tx.x - fp.x) * sg;
	float tmp = vp*vp - vt*vt;

	float fx = x + vt * (x*vt + sqrt(x*x * vp*vp + y*y * tmp)) / tmp;

	out_fake.x = std::max(0.0f, std::min(_sx, fp.x + fx*cg - y*sg));
	out_fake.y = std::max(0.0f, std::min(_sy, fp.y + fx*sg + y*cg));
	return true;
}

GC_RigidBodyStatic* Level::TraceNearest( Grid<ObjectList> &list,
                                         const GC_RigidBodyStatic* ignore,
                                         const vec2d &x0,      // координаты начала
                                         const vec2d &a,       // направление
                                         vec2d *ht,
                                         vec2d *norm) const
{
	DbgLine(x0, x0 + a);

	struct SelectNearest
	{
		const GC_RigidBodyStatic *ignore;
		vec2d x0;
		vec2d lineCenter;
		vec2d lineDirection;

		GC_RigidBodyStatic *result;
		vec2d resultPos;
		vec2d resultNorm;

		SelectNearest()
			: result(NULL)
		{
		}

		bool Select(GC_RigidBodyStatic *obj, vec2d norm, float enter, float exit)
		{
			if( ignore != obj )
			{
				result = obj;
				resultPos = lineCenter + lineDirection * enter;
				resultNorm = norm;

				lineDirection *= enter + 0.5f;
				lineCenter = x0 + lineDirection / 2;
			}
			return false;
		}
		inline const vec2d& GetCenter() const { return lineCenter; }
		inline const vec2d& GetDirection() const { return lineDirection; }
	};
	SelectNearest selector;
	selector.ignore = ignore;
	selector.x0 = x0;
	selector.lineCenter = x0 + a/2;
	selector.lineDirection = a;
	RayTrace(list, selector);
	if( selector.result )
	{
		if( ht ) *ht = selector.resultPos;
		if( norm ) *norm = selector.resultNorm;
	}
	return selector.result;
}

void Level::TraceAll( Grid<ObjectList> &list,
                      const vec2d &x0,      // координаты начала
                      const vec2d &a,       // направление
                      std::vector<CollisionPoint> &result) const
{
	struct SelectAll
	{
		vec2d lineCenter;
		vec2d lineDirection;

		std::vector<CollisionPoint> &result;

		explicit SelectAll(std::vector<CollisionPoint> &r)
			: result(r)
		{
		}

		bool Select(GC_RigidBodyStatic *obj, vec2d norm, float enter, float exit)
		{
			CollisionPoint cp;
			cp.obj = obj;
			cp.normal = norm;
			cp.enter = enter;
			cp.exit = exit;
			result.push_back(cp);
			return false;
		}
		inline const vec2d& GetCenter() const { return lineCenter; }
		inline const vec2d& GetDirection() const { return lineDirection; }
	};
	SelectAll selector(result);
	selector.lineCenter = x0 + a/2;
	selector.lineDirection = a;
	RayTrace(list, selector);
}

void Level::DrawBackground(size_t tex) const
{
	const LogicalTexture &lt = g_texman->Get(tex);
	MyVertex *v = g_render->DrawQuad(lt.dev_texture);
	v[0].color = 0xffffffff;
	v[0].u = 0;
	v[0].v = 0;
	v[0].x = 0;
	v[0].y = 0;
	v[1].color = 0xffffffff;
	v[1].u = _sx / lt.pxFrameWidth;
	v[1].v = 0;
	v[1].x = _sx;
	v[1].y = 0;
	v[2].color = 0xffffffff;
	v[2].u = _sx / lt.pxFrameWidth;
	v[2].v = _sy / lt.pxFrameHeight;
	v[2].x = _sx;
	v[2].y = _sy;
	v[3].color = 0xffffffff;
	v[3].u = 0;
	v[3].v = _sy / lt.pxFrameHeight;
	v[3].x = 0;
	v[3].y = _sy;
}

void Level::Step(const ControlPacketVector &ctrl, float dt)
{
	++_steps;

	_time          += dt;
	_ctrlSentCount -= 1;
	_timeBuffer    -= dt;

	// checked once per frame: all peers must stop at the same frame
	if( g_conf.sv_timelimit.GetInt() && g_conf.sv_timelimit.GetInt() * 60 <= _time )
	{
		HitLimit();
	}

	if( !_frozen )
	{
		ControlPacketVector::const_iterator ctrlIt = ctrl.begin();
		FOREACH( GetList(LIST_players), GC_Player, p )
		{
			if( p->IsKilled() ) continue; // dead objects can linger in the list until they are freed
			if( GC_PlayerHuman *ph = dynamic_cast<GC_PlayerHuman *>(p) )
			{
				VehicleState vs;
				ctrlIt->tovs(vs);
				ph->SetControllerState(vs);

				++ctrlIt;
			}
		}
		assert(ctrlIt == ctrl.end());


		_safeMode = false;
		for( ObjectList::safe_iterator it = ts_fixed.safe_begin(); it != ts_fixed.end(); ++it )
		{
			assert(!(*it)->IsKilled());
			(*it)->TimeStepFixed(dt);
		}
		GC_RigidBodyDynamic::ProcessResponse(dt);
		_safeMode = true;
	}

	RunCmdQueue(dt);


	//
	// detect sync lost error
	//

#ifdef NETWORK_DEBUG
	if( g_client )
	{
		if( !_dump )
		{
			char fn[MAX_PATH];
			sprintf_s(fn, "network_dump_%u_%u.txt", GetTickCount(), GetCurrentProcessId());
			_dump = fopen(fn, "w");
			assert(_dump);
		}
		++_frame;
		fprintf(_dump, "\n### frame %04d ###\n", _frame);

		DWORD dwCheckSum = 0;
		for( ObjectList::safe_iterator it = ts_fixed.safe_begin(); it != ts_fixed.end(); ++it )
		{
			if( DWORD cs = (*it)->checksum() )
			{
				dwCheckSum = dwCheckSum ^ cs ^ 0xD202EF8D;
				dwCheckSum = (dwCheckSum >> 1) | ((dwCheckSum & 0x00000001) << 31);
				fprintf(_dump, "0x%08x -> local 0x%08x, global 0x%08x  (%s)\n", (*it), cs, dwCheckSum, typeid(**it).name());
			}
		}
		_checksum = dwCheckSum;
		fflush(_dump);
		if( 0 == _frame % 900 )
		{
			// leak check: these numbers must not grow over a long game
			TRACE("frame %d objects: %u total, %u sounds, %u fixed, %u floating", _frame,
				(unsigned) GetList(LIST_objects).size(), (unsigned) GetList(LIST_sounds).size(),
				(unsigned) ts_fixed.size(), (unsigned) ts_floating.size());
		}
		if( 0 == _frame % 30 )
		{
			FOREACH( GetList(LIST_players), GC_Player, p )
			{
				if( p->GetVehicle() )
					TRACE("frame %d (t=%u ms): %s at (%.0f, %.0f)", _frame, GetTickCount(), p->GetNick().c_str(), p->GetVehicle()->GetPos().x, p->GetVehicle()->GetPos().y);
			}
		}
	}
#endif
}

// Adjusts the input delay (the number of control packets kept in flight) to the connection.
// The server sends frames by its clock and repeats the previous packet of a player whose packet
// is late, so a short delay costs only corrections of our own tank. Once a second the server
// reports how many of our packets were ahead of its frames at the worst moment.
void Level::AutoLatency(float dt)
{
	_autoLatencyHold -= dt;
	_autoLatencyNoLower -= dt;
	_autoLatencyCatchUp -= dt;
	// after a stall of our own (a hang, a dragged window) we are far behind the server and our
	// packets come late until we catch up; a longer delay would not have helped
	if( g_client->GetFramesQueued() > (size_t) __max(6, g_conf.sv_fps.GetInt() / 5) ) // 200 ms behind
		_autoLatencyCatchUp = 2.0f;
}

void Level::OnReserveReport(int reserve)
{
	if( !g_conf.cl_autolatency.Get() || !g_client || !g_client->_gameStarted || g_client->IsReplay() )
		return;

	int latency = _netLatency;
	int maxLatency = __max(1, g_conf.sv_fps.GetInt()); // one second of input delay at most

	if( g_client->GetFramesQueued() > (size_t) __max(6, g_conf.sv_fps.GetInt() / 5) ) // 200 ms behind
		_autoLatencyCatchUp = 2.0f; // the report may come right after our own stall, before TimeStep sees it

	if( reserve < 0 )
	{
		_autoLatencyGood = 0;
		if( _autoLatencyHold <= 0 && _autoLatencyCatchUp <= 0 && latency < maxLatency )
		{
			TRACE("cl: some of our packets came too late");
			SetNetLatency(latency + 1);
			_autoLatencyHold = 1.0f;     // the next report must already see the new delay
			// lowering every few seconds and raising again made a late packet every 10-15 s;
			// the shorter delay has just proved too short, keep the spare frame for a while
			_autoLatencyNoLower = 30.0f;
		}
	}
	else if( reserve >= 2 )
	{
		// two spare packets all the time: one of them is enough
		if( ++_autoLatencyGood >= 5 && _autoLatencyHold <= 0 && _autoLatencyNoLower <= 0 && latency > 0 )
		{
			SetNetLatency(latency - 1);
			_autoLatencyHold = 5.0f;
			_autoLatencyGood = 0;
		}
	}
	else
	{
		_autoLatencyGood = 0;
	}
}

void Level::SetNetLatency(int latency)
{
	TRACE("cl: input delay %d -> %d frames", _netLatency, latency);
	_netLatency = latency; // not saved: the next game and the single player game start from cl_latency
	if( g_gui )
	{
		char buf[128];
		sprintf_s(buf, g_lang.net_msg_auto_latency.Get().c_str(), latency);
		static_cast<UI::Desktop*>(g_gui->GetDesktop())->GetMsgArea()->WriteLine(buf);
	}
}

void Level::TimeStep(float dt)
{
	FOREACH_SAFE( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->KillWhenFinished();
	}

	_defaultCamera.HandleMovement(_sx, _sy, (float) g_render->GetWidth(), (float) g_render->GetHeight());

	if( IsGamePaused() )
	{
		return;
	}


	dt *= g_conf.sv_speed.GetFloat() / 100.0f;
	assert(dt >= 0);
	assert(!GetEditorMode());


	//
	// apply dt filter
	//

	if( g_conf.cl_dtwindow.GetInt() > 1 )
	{
		_dt.push_back(dt);
		while( (signed) _dt.size() > g_conf.cl_dtwindow.GetInt() )
		{
			_dt.pop_front();
		}

		dt = 0;
		for( std::deque<float>::const_iterator it = _dt.begin(); it != _dt.end(); ++it )
		{
			dt += (*it);
		}
		dt /= (float) _dt.size();
	}

	float dt_fixed = g_client ? 1.0f / g_conf.sv_fps.GetFloat() : dt;

	int ctrlSent = 0;
	// a delay is only needed to hide the network round trip; a replay steps many frames per call
	static const int REPLAY_STEPS = 100;
	bool replay = g_client && g_client->IsReplay();
	int latency = g_client ? (replay ? REPLAY_STEPS : _netLatency) : 0;
	while( !_frozen && _ctrlSentCount <= latency )
	{
		//
		// read controller state for local players
		//
		std::vector<VehicleState> ctrl;
		FOREACH( GetList(LIST_players), GC_Player, p )
		{
			if( p->IsKilled() ) continue; // Step skips dead players too
			if( GC_PlayerLocal *pl = dynamic_cast<GC_PlayerLocal *>(p) )
			{
				VehicleState vs;
				pl->ReadControllerStateAndStepPredicted(vs, dt_fixed);
				ctrl.push_back(vs);
			}
		}


		//
		// send ctrl
		//
		_abstractClient.Send(ctrl
#ifdef NETWORK_DEBUG
			, _checksum, _frame
#endif
		);
		++_ctrlSentCount;
		++ctrlSent;
	}


	_timeBuffer += dt * _abstractClient.GetBoost();//g_conf.cl_boost.GetFloat();
	float bufmax = (g_conf.cl_latency.GetFloat()*0+1 + 1) / g_conf.sv_fps.GetFloat();
	counterDrops.Push(_timeBuffer - bufmax);

	if( _timeBuffer > bufmax )
	{
		_timeBuffer = bufmax;//0;
	}

	if( replay )
	{
		_timeBuffer = dt_fixed * REPLAY_STEPS;
		_playoutWait = false;
	}

	counterTimeBuffer.Push(_timeBuffer);
	counterDt.Push(dt);

	NetworkStats stats = {0};
	if( g_client ) g_client->GetStatistics(&stats);
	counterBytesPending.Push((float) stats.bytesPending);

	assert(_ctrlSentCount > 0);

	// The server sends frames by its own clock. Stepping each one the moment it comes would
	// follow every wobble of the network and of the host's main loop, so a client that ran out
	// of frames waits until a couple are queued and then steps by its own clock again.
	static const size_t PLAYOUT_FRAMES = 2;
	if( g_client && _playoutWait )
	{
		if( g_client->GetFramesQueued() >= PLAYOUT_FRAMES )
			_playoutWait = false;
		else
			_timeBuffer = __min(_timeBuffer, 0.0f); // no burst of steps afterwards
	}

	if( !(g_client && _playoutWait) && _timeBuffer + dt_fixed / 2 > 0 )
	{
		do
		{
			ControlPacketVector cpv;
			if( _abstractClient.Recv(cpv) )
			{
				Step(cpv, dt_fixed);
			}
			else
			{
				if( g_client )
				{
					_playoutWait = true;
					_timeBuffer = __min(_timeBuffer, 0.0f);
				}
				break;
			}
		} while( _timeBuffer > 0 && _ctrlSentCount > 0 && !_limitHit );
	}

	if( g_client )
	{
		g_client->GetStatistics(&stats);
		AutoLatency(dt);
	}


	if( !_frozen )
	{
		_safeMode = false;
		ObjectList::safe_iterator it = ts_floating.safe_begin();
		while( it != ts_floating.end() )
		{
			assert(!(*it)->IsKilled());
			(*it)->TimeStepFloat(dt);
			++it;
		}
		_safeMode = true;
	}



#if 0
#ifdef _DEBUG
	// check for dead objects
	OBJECT_LIST::safe_iterator it = GetList(LIST_objects).safe_begin();
	while( GetList(LIST_objects).end() != it )
	{
		assert(!(*it)->IsKilled());
		++it;
	}
#endif
#endif

	counterSteps.Push((float) _steps);
	counterCtrlSent.Push((float) ctrlSent/*g_conf.cl_latency.GetFloat()*/);
	_steps = 0;

	if( g_client )
	{
		counterBytesSent.Push((float) g_client->_peer->GetSentRecent());
	}
}

void Level::RunCmdQueue(float dt)
{
	assert(_safeMode);

	lua_State * const L = g_env.L;

	lua_getglobal(L, "pushcmd");
	assert(LUA_TFUNCTION == lua_type(L, -1));
	lua_getupvalue(L, -1, 1);
	int queueidx = lua_gettop(L);

	for( lua_pushnil(L); lua_next(L, queueidx); lua_pop(L, 1) )
	{
		// -2 -> key; -1 -> value(table)

		lua_rawgeti(L, -1, 2);
		lua_Number time = lua_tonumber(L, -1) - dt;
		lua_pop(L, 1);

		if( time <= 0 )
		{
			// call function and remove it from queue
			lua_rawgeti(L, -1, 1);
			if( lua_pcall(L, 0, 0, 0) )
			{
				GetConsole().WriteLine(1, lua_tostring(g_env.L, -1));
				lua_pop(g_env.L, 1); // pop the error message
			}
			lua_pushvalue(L, -2); // push copy of the key
			lua_pushnil(L);
			lua_settable(L, queueidx);
		}
		else
		{
			// update time value
			lua_pushnumber(L, time);
			lua_rawseti(L, -2, 2);
		}
	}

	assert(lua_gettop(L) == queueidx);
	lua_pop(L, 2); // pop results of lua_getglobal and lua_getupvalue
}

// where the player of this camera looks from: his vehicle, or the camera centre while he is dead
static vec2d GetViewerPos(const GC_Camera *camera, const FRECT &world)
{
	GC_Player *player = GetRawPtr(camera->GetPlayer());
	if( player && !player->IsKilled() && player->GetVehicle() )
		return player->GetVehicle()->GetVisual()->GetPos();
	return vec2d((world.left + world.right) / 2, (world.top + world.bottom) / 2);
}

bool Level::IsVisibleFrom(const std::vector<vec2d> &viewers, const vec2d &target) const
{
	for( size_t i = 0; i < viewers.size(); ++i )
	{
		vec2d d = target - viewers[i];
		if( d.sqr() < 1 )
			return true; // his own vehicle
		if( !TraceNearest(const_cast<Grid<ObjectList>&>(grid_walls), NULL, viewers[i], d, NULL, NULL) )
			return true;
	}
	return false;
}

void Level::Render() const
{
	g_render->SetAmbient(g_conf.sv_nightmode.Get() ? (GetEditorMode() ? 0.5f : 0) : 1);

	if( GetEditorMode() || GetList(LIST_cameras).empty() )
	{
		// render from default camera
		g_render->Camera(NULL, _defaultCamera.GetPosX(), _defaultCamera.GetPosY(), _defaultCamera.GetZoom(), 0);

		FRECT world;
		world.left = _defaultCamera.GetPosX();
		world.top = _defaultCamera.GetPosY();
		world.right = world.left + (float) g_render->GetWidth() / _defaultCamera.GetZoom();
		world.bottom = world.top + (float) g_render->GetHeight() / _defaultCamera.GetZoom();

		RenderInternal(world, NULL); // editor and intro: everything is visible
	}
	else
	{
		if( g_render->GetWidth() >= int(_sx) && g_render->GetHeight() >= int(_sy) )
		{
			// render from single camera with maximum shake
			float max_shake = -1;
			GC_Camera *singleCamera = NULL;
			FOREACH( GetList(LIST_cameras), GC_Camera, pCamera )
			{
				if( pCamera->GetShake() > max_shake )
				{
					singleCamera = pCamera;
					max_shake = pCamera->GetShake();
				}
			}
			assert(singleCamera);

			FRECT world;
			singleCamera->GetWorld(world);

			RECT screen;
			singleCamera->GetScreen(screen);

			g_render->Camera(&screen,
				world.left,
				world.top,
				singleCamera->GetZoom(),
				g_conf.g_rotcamera.Get() ? singleCamera->GetAngle() : 0);

			// one picture for all local players: a light is shown if any of them can see it
			std::vector<vec2d> viewers;
			FOREACH( GetList(LIST_cameras), GC_Camera, pCamera )
			{
				if( !pCamera->IsKilled() )
				{
					FRECT cameraWorld;
					pCamera->GetWorld(cameraWorld);
					viewers.push_back(GetViewerPos(pCamera, cameraWorld));
				}
			}
			RenderInternal(world, &viewers);
		}
		else
		{
			// render from each camera
			FOREACH( GetList(LIST_cameras), GC_Camera, pCamera )
			{
				FRECT world;
				pCamera->GetWorld(world);

				RECT screen;
				pCamera->GetScreen(screen);

				g_render->Camera(&screen,
					world.left,
					world.top,
					pCamera->GetZoom(),
					g_conf.g_rotcamera.Get() ? pCamera->GetAngle() : 0);

				std::vector<vec2d> viewers(1, GetViewerPos(pCamera, world));
				RenderInternal(world, &viewers);
			}
		}
	}


#ifdef _DEBUG
	FOREACH( g_level->GetList(LIST_players), GC_Player, p )
	{
		if( GC_PlayerAI *pp = dynamic_cast<GC_PlayerAI *>(p) )
		{
			pp->debug_draw();
		}
	}
#endif

	if( !_dbgLineBuffer.empty() )
	{
		g_render->DrawLines(&*_dbgLineBuffer.begin(), _dbgLineBuffer.size());
#ifdef _DEBUG
		if( !GetAsyncKeyState(VK_BACK) )
#endif
		{
			_dbgLineBuffer.clear();
		}
	}
}

void Level::RenderInternal(const FRECT &world, const std::vector<vec2d> *viewers) const
{
	//
	// draw lights to alpha channel
	//

	g_render->SetMode(RM_LIGHT);
	if( g_conf.sv_nightmode.Get() )
	{
		float xmin = std::max(0.0f, world.left);
		float ymin = std::max(0.0f, world.top);
		float xmax = std::min(_sx, world.right);
		float ymax = std::min(_sy, world.bottom);

		// With one viewer, what he cannot see (behind walls) is taken out of the light map after all
		// lights are drawn: a tank around the corner stays dark while the beam of its headlights is
		// seen where it reaches the open space. Otherwise lights of tanks out of sight are skipped.
		bool viewMask = viewers && 1 == viewers->size() && g_conf.g_lightshadows.Get();

		FOREACH( GetList(LIST_lights), GC_Light, pLight )
		{
			assert(!pLight->IsKilled());
			if( pLight->IsActive() &&
				pLight->GetPos().x + pLight->GetRenderRadius() > xmin &&
				pLight->GetPos().x - pLight->GetRenderRadius() < xmax &&
				pLight->GetPos().y + pLight->GetRenderRadius() > ymin &&
				pLight->GetPos().y - pLight->GetRenderRadius() < ymax )
			{
				// another tank behind a wall stays dark: its headlights would give it away
				if( viewers && !viewMask && pLight->NeedsLineOfSight() && !IsVisibleFrom(*viewers, pLight->GetTraceOrigin()) )
					continue;
				pLight->Shine();
			}
		}

		if( viewMask )
		{
			const vec2d &eye = viewers->front();
			float reach = 0;
			reach = std::max(reach, (vec2d(world.left, world.top) - eye).len());
			reach = std::max(reach, (vec2d(world.right, world.top) - eye).len());
			reach = std::max(reach, (vec2d(world.left, world.bottom) - eye).len());
			reach = std::max(reach, (vec2d(world.right, world.bottom) - eye).len());
			if( GC_Light::DrawWallShadows(eye, reach) )
				g_render->ShadowsDarken();
		}

		// stencil shadows have hard edges; blurring the light map makes them gradual
		if( g_conf.g_lightshadows.Get() && g_conf.g_lightblur.GetFloat() > 0 )
			g_render->BlurLight(g_conf.g_lightblur.GetFloat());
	}


	//
	// draw world to rgb
	//

	g_render->SetMode(RM_WORLD);

	// background texture
	DrawBackground(_texBack);
	if( GetEditorMode() && g_conf.ed_drawgrid.Get() )
		DrawBackground(_texGrid);


	int xmin = __max(0, int(world.left / LOCATION_SIZE));
	int ymin = __max(0, int(world.top / LOCATION_SIZE));
	int xmax = __min(_locationsX - 1, int(world.right / LOCATION_SIZE));
	int ymax = __min(_locationsY - 1, int(world.bottom / LOCATION_SIZE) + 1);

	for( int z = 0; z < Z_COUNT; ++z )
	{
		for( int x = xmin; x <= xmax; ++x )
		for( int y = ymin; y <= ymax; ++y )
		{
			// FIXME: using of global g_level
			FOREACH(g_level->z_grids[z].element(x,y), GC_2dSprite, object)
			{
				assert(!object->IsKilled());
				object->Draw();
				assert(!object->IsKilled());
			}
		}

		// loop over globals
		// FIXME: using of global g_level
		FOREACH( g_level->z_globals[z], GC_2dSprite, object )
		{
			assert(!object->IsKilled());
			object->Draw();
			assert(!object->IsKilled());
		}
	}
}

#ifdef _DEBUG
void Level::DbgLine(const vec2d &v1, const vec2d &v2, SpriteColor color) const
{
	_dbgLineBuffer.push_back(MyLine());
	MyLine &line = _dbgLineBuffer.back();
	line.begin = v1;
	line.end = v2;
	line.color = color;
}
#endif

bool Level::IsGamePaused() const
{ 
	// a local pause (menu, lost focus) must not stop a network game: every peer runs the same lockstep world
	return g_env.pause > 0 && !g_client && _gameType != GT_INTRO
		|| _limitHit 
		|| _modeEditor
		|| g_client && !g_client->_gameStarted;
}

GC_Object* Level::FindObject(const string_t &name) const
{
	std::map<string_t, const GC_Object*>::const_iterator it = _nameToObjectMap.find(name);
	return _nameToObjectMap.end() != it ? const_cast<GC_Object*>(it->second) : NULL;
}

void Level::OnChangeSoundVolume()
{
	FOREACH( GetList(LIST_sounds), GC_Sound, pSound )
	{
		pSound->UpdateVolume();
	}
}

void Level::OnChangeNightMode()
{
	FOREACH( GetList(LIST_lights), GC_Light, pLight )
	{
		assert(!pLight->IsKilled());
		pLight->Update();
	}
}

///////////////////////////////////////////////////////////////////////////////

void Level::AbstractClient::Send(std::vector<VehicleState> &ctrl
#ifdef NETWORK_DEBUG
		  , DWORD cs, int frame
#endif
		  )
{
	if( g_client )
	{
		assert(1 == ctrl.size());
		ControlPacket cp;
		cp.fromvs(ctrl[0]);
#ifdef NETWORK_DEBUG
		cp.checksum = cs;
		cp.frame = frame;
#endif
		g_client->SendControl(cp);
	}
	else
	{
		_cpv.push_back(ControlPacketVector());
		_cpv.back().resize(ctrl.size());
		for( size_t i = 0; i < ctrl.size(); ++i )
		{
			_cpv.back()[i].fromvs(ctrl[i]);
		}
	}
}

bool Level::AbstractClient::Recv(ControlPacketVector &result)
{
	if( g_client )
	{
		return g_client->RecvControl(result);
	}
	if( !_cpv.empty() )
	{
		result.swap(_cpv.front());
		_cpv.pop_front();
		return true;
	}
	return false;
}

float Level::AbstractClient::GetBoost() const
{
	// The server does not wait for anybody, so a client that fell behind (a stall, a slower
	// clock) catches up by stepping faster until about three frames are left in the queue.
	if( g_client )
	{
		size_t queued = g_client->GetFramesQueued();
		if( queued > 3 )
			return __min(4.0f, 1.0f + (float) (queued - 3) * 0.1f);
	}
	return g_conf.cl_boost.GetFloat();
}


///////////////////////////////////////////////////////////////////////////////
// end of file
