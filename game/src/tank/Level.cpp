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


////////////////////////////////////////////////////////////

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
  , _time(0)
  , _limitHit(false)
  , _frozen(false)
  , _safeMode(true)
  , _locationsX(0)
  , _locationsY(0)
  , _sx(0)
  , _sy(0)
  , _seed(1)
  , _gameType(-1)
  , _serviceListener(NULL)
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
	_scheduler.Reset();
	_time = 0;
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

bool Level::init_intro()
{
	TRACE("Running startup script '%s'", FILE_STARTUP);
	const bool ok = script_exec_file(g_env.L, FILE_STARTUP);
	_gameType = GT_INTRO;
	return ok;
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
		Import(g_fs->Open(mapName)->QueryStream(), nullptr);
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
	Import(s, &seed);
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
	assert(ObjectTypes::IsRegistered(type));
	return ObjectTypes::GetTypeInfo(type).Create(x, y);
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
					for( int i = 0; i < ObjectTypes::GetTypeCount(); ++i )
					{
						if( object->GetType() == ObjectTypes::GetTypeByIndex(i)
						    && (-1 == layer || ObjectTypes::GetTypeInfoByIndex(i).layer == layer) )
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

void Level::Step(const ControlPacketVector &ctrl, float dt)
{
	_time += dt;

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

void Level::ReadLocalControls(std::vector<VehicleState> &ctrl, float dt)
{
	FOREACH( GetList(LIST_players), GC_Player, p )
	{
		if( p->IsKilled() ) continue; // Step skips dead players too
		if( GC_PlayerLocal *pl = dynamic_cast<GC_PlayerLocal *>(p) )
		{
			VehicleState vs;
			pl->ReadControllerStateAndStepPredicted(vs, dt);
			ctrl.push_back(vs);
		}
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


	dt = _scheduler.FilterDt(dt);
	_scheduler.Run(*this, dt);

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
// end of file
