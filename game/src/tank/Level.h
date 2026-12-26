// Level.h

#pragma once

#include "ObjectListener.h"
#include "gc/Object.h" // FIXME!
#include "gc/RigidBody.h"

#include "network/ControlPacket.h"

#include "video/RenderBase.h"

#include "DefaultCamera.h"
#include "StepScheduler.h"
#include "Field.h"
#include "ObjectTypes.h"


namespace FS
{
	class Stream;
}

///////////////////////////////////////////////////////////////////////////////

class GC_Object;
class GC_2dSprite;
class GC_Player;


//////////////////////

struct IEditorModeListener
{
	virtual void OnEditorModeChanged(bool editorMode) = 0;
};

class EditorModeListenerHelper: private IEditorModeListener
{
protected:
	EditorModeListenerHelper();
	~EditorModeListenerHelper();
};

// The game world: its objects, the lists and grids that find them, one step of the game (Step),
// tracing and the deterministic random numbers. Around it, in their own files:
//   StepScheduler - when the world steps (input delay, network rhythm)
//   WorldView     - how the world is drawn
//   ObjectTypes   - the types of objects a map can hold
//   Field         - the cells for path finding
//   LevelSave.cpp - saved games, network snapshots, map files
class Level
{
	friend class GC_Object;

	std::map<const GC_Object*, string_t>  _objectToStringMaps[32];
	std::map<string_t, const GC_Object*>  _nameToObjectMap; // TODO: try to avoid name string duplication


	struct SaveHeader
	{
		DWORD dwVersion;
		DWORD dwGameType;
		bool  nightmode;
		float timelimit;
		int   fraglimit;
		float time;
		int   width;
		int   height;
		char  theme[MAX_PATH];
		unsigned long seed;  // net_rand state: a network snapshot continues the same sequence
		int   frame;         // NETWORK_DEBUG frame counter
		DWORD checksum;      // NETWORK_DEBUG checksum of that frame
	};

	ObjectList _objectLists[GLOBAL_LIST_COUNT];
	std::set<IEditorModeListener*> _editorModeListeners;
	bool    _modeEditor;
	unsigned int _explorationRevision = 0;
	FRECT _snowBounds{};
	int _snowStride = 0;
	std::vector<float> _snow;
	void BuildSnowMap();

public:

#ifndef NDEBUG
	std::set<GC_Object*> _garbage;
#endif

#ifdef NETWORK_DEBUG
	DWORD _checksum;
	int _frame;
	FILE *_dump;
#endif

	ObjectList& GetList(GlobalListID id) { return _objectLists[id]; }
	const ObjectList& GetList(GlobalListID id) const { return _objectLists[id]; }

	Grid<ObjectList>  grid_rigid_s;
	Grid<ObjectList>  grid_walls;
	Grid<ObjectList>  grid_wood;
	Grid<ObjectList>  grid_water;
	Grid<ObjectList>  grid_pickup;

	ObjectList     ts_floating;
	ObjectList     ts_fixed;

	// graphics
	ObjectList        z_globals[Z_COUNT];
	Grid<ObjectList>  z_grids[Z_COUNT];

	ObjectListener *_serviceListener;
	DefaultCamera _defaultCamera;

/////////////////////////////////////
//settings
	bool    _frozen;
	bool    _limitHit;  // достигнут fraglimit или timelimit
	float   _sx, _sy;   // размер уровня

	int _locationsX;
	int _locationsY;

	DWORD    _gameType;

	string_t _infoAuthor;
	string_t _infoEmail;
	string_t _infoUrl;
	string_t _infoDesc;
	string_t _infoTheme;
	string_t _infoOnInit;


/////////////////////////////////////////////////////
//network

	unsigned long _seed;

/////////////////////////////////////
public:
	float _time;

	// one frame of the world with every player's input; StepScheduler decides when
	void Step(const ControlPacketVector &ctrl, float dt);
	// the local players' input for the next frame; their predicted tanks step by it
	void ReadLocalControls(std::vector<VehicleState> &ctrl, float dt);

	// the network rhythm: not part of the world, not saved, survives a snapshot
	StepScheduler _scheduler;

	Field _field;

	bool  _safeMode;

/////////////////////////////////////////////////////
	Level();
	~Level();


	void AddEditorModeListener(IEditorModeListener *ls);
	void RemoveEditorModeListener(IEditorModeListener *ls);

	void Resize(int X, int Y);
	void Clear();
	unsigned int GetExplorationRevision() const { return _explorationRevision; }

	void HitLimit();


	bool init_intro();
	bool init_emptymap(int X, int Y);
	bool init_import_and_edit(const char *mapName);

	void init_newdm(const SafePtr<FS::Stream> &s, unsigned long seed);
	struct BridgeMatch
	{
		static constexpr int TeamSize = 8;
		static constexpr int PlayerCount = 2 * TeamSize;
		static constexpr int RoundSeconds = 5 * 60;
		bool Finished(int wins) const { return blue >= wins || red >= wins; }

		int round = 0;
		int blue = 0, red = 0;
		int winner = 0;
		double remaining = RoundSeconds;
		double intermission = 0;
		bool spawning = false;
	};
	BridgeMatch bridges;
	static constexpr int FortressDefenders = 1;
	static constexpr int FortressAttackers = 2;
	bool IsFortressMap() const;
	GC_RigidBodyStatic *GetFortressObjective() const;
	bool HasTeamRounds() const;
	bool IsBattleRoyale() const;
	float WeaponRangeScale() const { return IsBattleRoyale() ? 1.5f : 1.0f; }
	float WeaponRange(float baseCells) const { return baseCells * WeaponRangeScale() * CELL_SIZE; }
	static constexpr float BattleShrinkStart = 120;
	static constexpr float BattleDuration = 420;
	static constexpr float DropTimes[] = {120, 240, 300};
	static constexpr float BattleFinalMinute = BattleDuration - 60;
	static constexpr int BattleFinalSide = 15;
	static constexpr float BattleFlagRadius = 1.5f * CELL_SIZE;
	bool BattleFlagActive() const { return _time >= BattleFinalMinute && IsBattleRoyale(); }
	vec2d BattleFlagCenter() const;
	GC_Player *BattleFlagOwner() const;
	struct BattleRegion
	{
		const char *marker;
		const char *ground;
		const char *brick;
		const char *concrete;
		const char *wood;
		DWORD mapColor;
	};
	static const BattleRegion battleRegions[4];
	FRECT BattleBounds(const BattleRegion &region) const;
	float SnowDepth(const vec2d &pos) const;
	float BattleRingSeconds() const;
	int BattleLastRing() const { return (int(_sx / CELL_SIZE) - BattleFinalSide + 1) / 2; }
	int BattleInsetAt(float seconds) const;
	int BattleInset() const { return BattleInsetAt(_time); }
	FRECT BattleArea(int inset) const;
	FRECT BattleArea() const { return BattleArea(BattleInset()); }
	struct AirDrop
	{
		static constexpr int WarningSeconds = 10;
		vec2d pos = vec2d(0,0);
		float landing = 0;
		bool open = false;
		bool Active() const { return landing > 0 && !open; }
		// Keep zero visible for the first second on the ground, even on instant pickup.
		int Countdown(float now) const
		{
			if (landing <= 0 || now < landing - WarningSeconds || now >= landing + 1) return -1;
			return int(ceilf(landing - now));
		}
	};
	AirDrop drops[4]; // Keep the four serialized slots, including the unused one.
	bool IsDropMarked(size_t index, unsigned checked) const
	{
		return drops[index].landing > 0 && !(checked & (1u << index));
	}
	void UpdateAirDrops(const FRECT &area);
	struct Tread
	{
		vec2d pos, dir;
		float time, lifetime;
	};
	std::deque<Tread> treads;
	void AdvanceBattleRoyale();
	int GetRoundWinLimit() const;
	int MapPlayerLimit() const;
	void PrepareMapRoster();
	void PrepareBridgeRoster();
	void AdvanceBridgeRound(float dt);
	void ResetBridgeRound();
	bool DiggingBoostEnabled() const;


public:
	bool IsEmpty() const;

	//
	// saving and loading (LevelSave.cpp)
	//

	void Unserialize(const char *fileName);
	void Serialize(const char *fileName);

	// Network game resynchronization (a player returns): every peer loads the same snapshot.
	// In a snapshot each human player is tagged with its network id, so every peer turns
	// its own player into GC_PlayerLocal and the others into GC_PlayerRemote.
	void SaveSnapshot(std::vector<char> &result);
	void LoadSnapshot(const std::vector<char> &data, unsigned short localId);

	// a cheap fingerprint of the world compared between peers to detect a desync
	DWORD GetChecksum() const;

private:
	void Serialize(const SafePtr<FS::Stream> &stream, bool snapshot);
	void Unserialize(const SafePtr<FS::Stream> &stream, bool snapshot, unsigned short localId);
public:

	void Export(const SafePtr<FS::Stream> &file);
	void Import(const SafePtr<FS::Stream> &file, const unsigned long *matchSeed);

	void PauseSound(bool pause);
	void Freeze(bool freeze) { _frozen = freeze; }

	void RunCmdQueue(float dt);
	void TimeStep(float dt);
	bool IsSafeMode() const { return _safeMode; }
	bool IsGamePaused() const;
	GC_Object* FindObject(const string_t &name) const;

	int   net_rand();
	float net_frand(float max);
	vec2d net_vrand(float len);

	bool CalcOutstrip( const vec2d &fp,    // fire point
                       float vp,           // speed of the projectile
                       const vec2d &tx,    // target position
                       const vec2d &tv,    // target velocity
                       vec2d &out_fake );  // out: fake target position


	//
	// tracing
	//

public:
	struct CollisionPoint
	{
		// A piercing hit can trigger scripts that remove later obstacles.
		SafePtr<GC_RigidBodyStatic> obj;
		vec2d normal;
		float enter;
		float exit;
	};

	bool HasLineOfSight(const vec2d &eye, const vec2d &target, const GC_RigidBodyStatic *ignore = nullptr) const;
	GC_RigidBodyStatic* TraceNearest( const Grid<ObjectList> &list,
	                             const GC_RigidBodyStatic* ignore,
	                             const vec2d &x0,      // координаты начала
	                             const vec2d &a,       // направление
	                             vec2d *ht   = NULL,
	                             vec2d *norm = NULL) const;

	void TraceAll( Grid<ObjectList> &list,
	               const vec2d &x0,      // координаты начала
	               const vec2d &a,       // направление
	               std::vector<CollisionPoint> &result) const;

	template<class SelectorType>
	void RayTrace(const Grid<ObjectList> &list, SelectorType &s) const;


	//
	// editing interface
	//
public:
	bool GetEditorMode() const { return _modeEditor; }
	void SetEditorMode(bool editorModeEnable);
	GC_Object* CreateObject(ObjectType type, float x, float y);
	GC_2dSprite* PickEdObject(const vec2d &pt, int layer);

	//
	// config callback handlers
	//

protected:
	void OnChangeSoundVolume();
	void OnChangeNightMode();

	//
	// debugging routines
	//
public:
	mutable std::vector<MyLine> _dbgLineBuffer;
	void DbgLine(const vec2d &v1, const vec2d &v2, SpriteColor color = 0x00ff00ff) const
#ifndef _DEBUG
	{} // do nothing in release mode
#endif
		;
};

///////////////////////////////////////////////////////////////////////////////


template<class SelectorType>
void Level::RayTrace(const Grid<ObjectList> &list, SelectorType &s) const
{
	//
	// overlap line
	//

	vec2d begin(s.GetCenter() - s.GetDirection()/2), end(s.GetCenter() + s.GetDirection()/2), delta(s.GetDirection());
	begin /= LOCATION_SIZE;
	end   /= LOCATION_SIZE;
	delta /= LOCATION_SIZE;

	const int halfBeginX = int(floor(begin.x - 0.5f));
	const int halfBeginY = int(floor(begin.y - 0.5f));

	const int halfEndX = int(floor(end.x - 0.5f));
	const int halfEndY = int(floor(end.y - 0.5f));

	static const int jitX[4] = {0,1,0,1};
	static const int jitY[4] = {0,0,1,1};

	const int stepx = delta.x > 0 ? 2 : -2;
	const int stepy = delta.y > 0 ? 2 : -2;

	const float p = delta.y * (begin.x - 0.5f) - delta.x * (begin.y - 0.5f);
	const float tx = p - delta.y * (float) stepx;
	const float ty = p + delta.x * (float) stepy;

	for( int i = 0; i < 4; i++ )
	{
		int cx = halfBeginX + jitX[i];
		int cy = halfBeginY + jitY[i];

		int count = (abs(cx-halfEndX - (cx<halfEndX))>>1) + (abs(cy-halfEndY - (cy<halfEndY))>>1);
		assert(count >= 0);

		do
		{
			// check current cell
			if( cx >= 0 && cx < _locationsX && cy >= 0 && cy < _locationsY )
			{
				const ObjectList &tmp_list = list.element(cx, cy);
				for( ObjectList::iterator it = tmp_list.begin(); it != tmp_list.end(); ++it )
				{
					GC_RigidBodyStatic *object = static_cast<GC_RigidBodyStatic *>(*it);
					if( object->CheckFlags(GC_FLAG_RBSTATIC_PHANTOM|GC_FLAG_RBSTATIC_TRACE0|GC_FLAG_OBJECT_KILLED) )
					{
						continue;
					}

					float hitEnter, hitExit;
					vec2d hitNorm;
					if( object->CollideWithLine(s.GetCenter(), s.GetDirection(), hitNorm, hitEnter, hitExit) )
					{
						assert(!_isnan(hitEnter) && _finite(hitEnter));
						assert(!_isnan(hitExit) && _finite(hitExit));
						assert(!_isnan(hitNorm.x) && _finite(hitNorm.x));
						assert(!_isnan(hitNorm.y) && _finite(hitNorm.y));
#ifndef NDEBUG
						for( int i = 0; i < 4; ++i )
						{
							g_level->DbgLine(object->GetVertex(i), object->GetVertex((i+1)&3));
						}
#endif
						if( s.Select(object, hitNorm, hitEnter, hitExit) )
						{
							return;
						}
					}
				}
			}

			// step to the next cell
			float t = delta.x * (float) cy - delta.y * (float) cx;
			if( fabs(t + tx) < fabs(t + ty) )
				cx += stepx;
			else
				cy += stepy;
		} while( count-- );
	}
}

///////////////////////////////////////////////////////////////////////////////
// end of file
