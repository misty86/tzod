// ai.cpp: implementation of the GC_PlayerAI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "ai.h"

#include "core/JobManager.h"
#include "core/Debug.h"

#include "fs/SaveFile.h"
#include "fs/MapFile.h"

#include "Macros.h"
#include "Functions.h"

#include "Vehicle.h"
#include "Turrets.h"
#include "Pickup.h"
#include "Player.h"
#include "Weapons.h"

#include "Camera.h"
#include "indicators.h"
#include "network/TankClient.h"
#include "video/RenderBase.h"
#include "config/Config.h"

///////////////////////////////////////////////////////////////////////////////
// Catmull-Rom interpolation

static void CatmullRom( const vec2d &p1, const vec2d &p2, const vec2d &p3, const vec2d &p4,
                        vec2d &out, float s )
{
	float s2 = s * s;
	float s3 = s2 * s;
	out = (p1*(2*s2-s3-s) + p2*(3*s3-5*s2+2) + p3*(4*s2-3*s3+s) + p4*(s3-s2)) * 0.5f;
}

///////////////////////////////////////////////////////////////////////////////

#define NODE_RADIUS         32.0f
#define MIN_PATH_ANGLE       0.8f

#define GRID_ALIGN(x, sz)    ((x)-(x)/(sz)*(sz)<(sz)/2)?((x)/(sz)):((x)/(sz)+1)

///////////////////////////////////////////////////////////////////////////////

JobManager<GC_PlayerAI> GC_PlayerAI::_jobManager;

static constexpr float BOT_VIEW_SCALE = 1.5f;

// 1.5 viewports centred on the bot. Split screen uses one player's world
// extent. Network peers must never consult their local renderer here.
static bool InBotView(const vec2d &origin, const vec2d &point)
{
	const vec2d d = point - origin;
	constexpr float halfExtent = BOT_VIEW_SCALE / 2;
	if( g_client )
		return fabsf(d.x) < g_client->botViewWidth * halfExtent && fabsf(d.y) < g_client->botViewHeight * halfExtent;

	FOREACH(g_level->GetList(LIST_cameras), GC_Camera, camera)
	{
		if( camera->IsKilled() ) continue;
		RECT screen;
		camera->GetScreen(screen);
		if( WIDTH(screen) <= 0 || HEIGHT(screen) <= 0 ) break;
		float width = (float) WIDTH(screen);
		float height = (float) HEIGHT(screen);
		if( width == g_render->GetWidth() && height == g_render->GetHeight() &&
			width >= g_level->_sx && height >= g_level->_sy )
		{
			width = g_level->_sx;
			height = g_level->_sy;
		}
		return fabsf(d.x) * camera->GetLayoutZoom() < width * halfExtent &&
		       fabsf(d.y) * camera->GetLayoutZoom() < height * halfExtent;
	}
	// Minimized windows can report a zero client area.
	const int w = g_render->GetWidth() > 0 ? g_render->GetWidth() : g_conf.r_width.GetInt();
	const int h = g_render->GetHeight() > 0 ? g_render->GetHeight() : g_conf.r_height.GetInt();
	return fabsf(d.x) < w * halfExtent && fabsf(d.y) < h * halfExtent;
}

IMPLEMENT_SELF_REGISTRATION(GC_PlayerAI)
{
	ED_SERVICE("ai", "obj_service_player_ai");
	return true;
}

GC_PlayerAI::GC_PlayerAI()
  : _isActive(true)
  , _desiredOffset(0)
  , _currentOffset(0)
  , _arrivalPoint(0,0)
  , _level(2)
  , _backTime(0)
  , _stickTime(0)
  , _favoriteWeaponType(INVALID_OBJECT_TYPE)
{
	SetL2(L2_PATH_SELECT);
	SetL1(L1_NONE);
}

GC_PlayerAI::GC_PlayerAI(FromFile)
  : GC_Player(FromFile())
{
}

GC_PlayerAI::~GC_PlayerAI()
{
}

void GC_PlayerAI::Serialize(SaveFile &f)
{
	GC_Player::Serialize(f);

	f.Serialize(_level);
	f.Serialize(_aiState_l1);
	f.Serialize(_aiState_l2);
	f.Serialize(_currentOffset);
	f.Serialize(_desiredOffset);
	f.Serialize(_favoriteWeaponType);
	f.Serialize(_pickupCurrent);
	f.Serialize(_target);
	f.Serialize(_arrivalPoint);
	f.Serialize(_backTime);
	f.Serialize(_stickTime);
	f.Serialize(_isActive);

	if( f.loading() )
	{
		size_t size;
		f.Serialize(size);
		while( size-- )
		{
			_attackList.push_back(AttackListType::value_type());
			f.Serialize(_attackList.back());
		}

		if( GetVehicle() )
		{
			_jobManager.RegisterMember(this);
		}
	}
	else
	{
		size_t size = _attackList.size();
		f.Serialize(size);
		for( AttackListType::iterator it = _attackList.begin(); _attackList.end() != it; ++it )
		{
			f.Serialize(*it);
		}
	}
}

void GC_PlayerAI::MapExchange(MapFile &f)
{
	GC_Player::MapExchange(f);
	MAP_EXCHANGE_INT(level, _level, 0);
	MAP_EXCHANGE_INT(active, _isActive, true);
}

void GC_PlayerAI::TimeStepFixed(float dt)
{
	GC_Player::TimeStepFixed(dt);

	if( !GetVehicle() )
	{
		return;
	}


//	GC_Camera::GetWorldMousePos(_arrivalPoint);


	VehicleState vs;
	ZeroMemory(&vs, sizeof(VehicleState));

	// clean the attack list
	struct helper{ static bool whether(const SafePtr<GC_RigidBodyStatic> &arg)
	{
		return arg->IsKilled();
	}};
	_attackList.remove_if(&helper::whether);

	// Target selection is staggered, but losing sight takes effect every tick.
	// The current path can still lead us to the last known position.
	if( _target && !_target->IsKilled() && !InBotView(GetVehicle()->GetPos(), _target->GetPos()) )
		FreeTarget();

	if( _pickupCurrent )
	{
		if( _pickupCurrent->IsKilled() || _pickupCurrent->GetCarrier() || !_pickupCurrent->GetVisible() ||
			!InBotView(GetVehicle()->GetPos(), _pickupCurrent->GetPos()) )
		{
			_pickupCurrent = NULL;
			if( _aiState_l2 == L2_PICKUP ) ClearPath();
		}
		else if( (_pickupCurrent->GetPos() - GetVehicle()->GetPos()).sqr() <
		          _pickupCurrent->GetRadius() * _pickupCurrent->GetRadius() )
		{
			vs._bState_AllowDrop = true;
		}
	}

	// получение настроек оружия
	AIWEAPSETTINGS weapSettings = {};
	if( GetVehicle()->GetWeapon() )
		GetVehicle()->GetWeapon()->SetupAI(&weapSettings);

	const bool diggers = g_level->FindObject("diggers_spawn") != nullptr;
	const bool digging = diggers && dynamic_cast<GC_Weap_Ram*>(GetVehicle()->GetWeapon());
	if( digging )
	{
		_escapeTime = 0;
		weapSettings.fDistanceMultipler = 1.2f;
	}

	// принятие решения
	if( _jobManager.TakeJob(this) && _isActive && _escapeTime <= 0 )
	{
		if (g_level->IsBattleRoyale())
			SelectBattleAction(&weapSettings);
		else if( (!diggers && !g_level->bridges.round) || !SelectDiggersAction(&weapSettings) )
			SelectState(&weapSettings);
	}


	// установка _currentOffset для понижения меткости стрельбы
	const float acc_speed = 0.4f; // угловая скорость движения мнимой цели
	if( dynamic_cast<GC_Vehicle *>(GetRawPtr(_target)) )
	{
		float len = fabsf(_desiredOffset - _currentOffset);
		if( acc_speed*dt >= len )
		{
			_currentOffset = _desiredOffset;

			static float d_array[5] = {0.186f, 0.132f, 0.09f, 0.05f, 0.00f};

			int lvl = __min(__max(_level, 0), 4); // _level comes from the map file
			float d = d_array[lvl];

			if( lvl > 2 )
			{
				d = d_array[lvl] *
					fabsf(static_cast<GC_Vehicle*>(GetRawPtr(_target))->_lv.len()) /
						static_cast<GC_Vehicle*>(GetRawPtr(_target))->GetMaxSpeed();
			}

			_desiredOffset = (d > 0) ? (g_level->net_frand(d) - d * 0.5f) : 0;
		}
		else
		{
			_currentOffset += (_desiredOffset - _currentOffset) * dt * acc_speed / len;
		}
	}
	else
	{
		_desiredOffset = 0;
		_currentOffset = 0;
	}

	// исполнение принятого решения
	DoState(&vs, &weapSettings, digging);
	
	_backTime -= dt;

	if( _isActive && !digging )
		RecoverMovement(vs, dt);
	else if( digging && (vs._bState_MoveForward || vs._bState_MoveBack) &&
	    GetVehicle()->_lv.len() < GetVehicle()->GetMaxSpeed() * 0.1f )
	{
		_stickTime += dt;
		if( _stickTime > 0.3f && _backTime <= 0 )
		{
			// A ram pressed against a wall or another tank needs a fresh run-up.
			_backTime = 0.4f;
			_stickTime = 0;
			ClearPath();
		}
	}
	else
	{
		_stickTime = 0;
	}


	//
	// управление фарами
	//
	switch( _level )
	{
	case 0:
	case 1:
		vs._bLight = true;
		break;
	case 2:
	case 3:
		vs._bLight = (NULL != _target);
		break;
	default:
		vs._bLight = false;
	}

	// send state to the vehicle
	GetVehicle()->SetState(vs);
	GetVehicle()->TimeStepFixed(dt);
	if( GetVehicle() ) // vehicle might be killed in its time step
	{
		GetVehicle()->GetVisual()->SyncWithParent(); // FIXME: cat tracks
	}
}

void GC_PlayerAI::RecoverMovement(VehicleState &state, float dt)
{
	auto tank = GetVehicle();
	const vec2d pos = tank->GetPos();
	const vec2d facing = tank->GetDirection();
	const bool battle = g_level->IsBattleRoyale();
	// A defender or a tank contesting the circle may deliberately hold still.
	if (battle && g_level->BattleFlagActive() &&
		(pos-g_level->BattleFlagCenter()).sqr() <= Level::BattleFlagRadius*Level::BattleFlagRadius)
	{
		_progressOrigin = pos;
		_stickTime = _escapeTime = 0;
		return;
	}
	if( _escapeTime <= 0 )
	{
		// Watch displacement, including failed turns and back-and-forth motion.
		// Allow a stationary bot to fight or clear a destructible obstacle.
		// In a narrow pocket the path finder can reject the start cell itself.
		// An empty path therefore still needs the same recovery timer.
		if( (state._bState_Fire && !battle) || (pos - _progressOrigin).sqr() >= CELL_SIZE*CELL_SIZE )
		{
			_progressOrigin = pos;
			_stickTime = 0;
			return;
		}
		_stickTime += dt;
		if( _stickTime < 1.4f ) return;

		// Probe the centre and both tracks. Favour a clear way out that needs
		// little turning, including backing straight out of a narrow entrance.
		float best = -FLT_MAX;
		for( int i = 0; i < 12; ++i )
		{
			const vec2d dir = Vec2dAddDirection(facing, vec2d(i * PI2 / 12));
			const vec2d side(-dir.y, dir.x);
			float freeDistance = 6 * CELL_SIZE;
			for( int track = -1; track <= 1; ++track )
			{
				const vec2d start = pos + side * (track * tank->GetHalfWidth());
				vec2d hit;
				if( g_level->TraceNearest(g_level->grid_rigid_s, tank, start, dir * freeDistance, &hit) )
					freeDistance = std::min(freeDistance, (hit - start).len());
				if( freeDistance < tank->GetHalfWidth() ) break;
			}
			// Water does not stop a projectile trace. Check the driving grid too.
			if (battle)
			{
				const auto area = g_level->BattleArea();
				for (float d = CELL_SIZE; d <= freeDistance; d += CELL_SIZE)
				{
					const vec2d point = pos + dir * d;
					if (point.x <= area.left || point.y <= area.top || point.x >= area.right ||
					    point.y >= area.bottom ||
					    g_level->_field(int(point.x/CELL_SIZE + 0.5f), int(point.y/CELL_SIZE + 0.5f)).Properties())
					{
						freeDistance = d - CELL_SIZE;
						break;
					}
				}
			}
			const float score = freeDistance + CELL_SIZE * fabsf(dir * facing)
				+ (battle ? g_level->net_frand(CELL_SIZE * 1.5f) : 0);
			if( score > best )
			{
				best = score;
				_escapeDirection = dir;
				// Back far enough to clear the mouth of a narrow passage.
				_escapeTime = std::min(1.1f, std::max(0.45f, freeDistance / tank->GetMaxSpeed()));
			}
		}
		ClearPath();
		if (battle)
		{
			// Get out of this pocket before trying the same supply again.
			_pickupCurrent = nullptr;
			_battleExploreUntil = g_level->_time + 5.0f;
		}
		_stickTime = 0;
	}

	const bool reverse = facing * _escapeDirection < 0;
	const vec2d heading = reverse ? -_escapeDirection : _escapeDirection;
	state._bExplicitBody = facing * heading < 0.999f;
	state._fBodyAngle = heading.Angle();
	state._bState_MoveForward = !reverse && facing * heading > 0.45f;
	state._bState_MoveBack = reverse && facing * heading > 0.45f;
	_escapeTime -= dt;
	if( _escapeTime <= 0 )
	{
		_progressOrigin = _arrivalPoint = pos;
		_backTime = 0;
	}
}

float GC_PlayerAI::CreatePath(float dst_x, float dst_y, float max_depth, bool bTest, const AIWEAPSETTINGS *ws, bool cover)
{
	if( dst_x < 0 || dst_x >= g_level->_sx || dst_y < 0 || dst_y >= g_level->_sy )
	{
		return -1;
	}

	Field::NewSession();
	Field &field = g_level->_field;

	std::priority_queue<
		RefFieldCell, std::vector<RefFieldCell>, std::greater<RefFieldCell>
	> open;

	int start_x = GRID_ALIGN(int(GetVehicle()->GetPos().x), CELL_SIZE);
	int start_y = GRID_ALIGN(int(GetVehicle()->GetPos().y), CELL_SIZE);
	int end_x = GRID_ALIGN(int(dst_x), CELL_SIZE);
	int end_y = GRID_ALIGN(int(dst_y), CELL_SIZE);

	FieldCell &start = field(start_x, start_y);

	// In a battle with limited ammunition use the open doorways for navigation.
	const bool battle = g_level->IsBattleRoyale();
	const bool canBreakWalls = GetVehicle()->GetWeapon() && !battle;
	const bool shrinking = battle && g_level->BattleInset() > 0;
	const FRECT safe = shrinking ? g_level->BattleArea() : FRECT{};
	auto CheckCell = [canBreakWalls, shrinking, safe, battle, &start](const FieldCell &cell)
	{
		// A pushed crate may cover the nearest node. Let the tank drive out.
		if (battle && cell._crateCount && &cell != &start) return false;
		if (shrinking && (cell.GetX()*CELL_SIZE < safe.left || cell.GetX()*CELL_SIZE >= safe.right ||
		                  cell.GetY()*CELL_SIZE < safe.top || cell.GetY()*CELL_SIZE >= safe.bottom)) return false;
		return canBreakWalls ? cell.Properties() != 0xff : cell.Properties() == 0;
	};

	if (!CheckCell(start) || !CheckCell(field(end_x, end_y))) return -1;

	start.Check();
	start.UpdatePath(0, end_x, end_y);
	start._prevCell  = NULL;

	open.push( RefFieldCell(start) );


	while( !open.empty() )
	{
		FieldCell &cn = open.top();
		open.pop();

		if( cn.GetX() == end_x && cn.GetY() == end_y )
			break; // путь найден


		// порядок проверки соседних узлов
		//    4 | 0 | 6
		//   ---+---+---
		//    2 | n | 3
		//   ---+---+---
		//    7 | 1 | 5
		//                         0  1  2  3  4  5  6  7
		static int   per_x[8] = {  0, 0,-1, 1,-1, 1, 1,-1 };  // смещение клетки по x
		static int   per_y[8] = { -1, 1, 0, 0,-1, 1,-1, 1 };  // смещение клетки по y
		static float dist [8] = {
			1.0f, 1.0f, 1.0f, 1.0f,
			1.4142f, 1.4142f, 1.4142f, 1.4142f };             // стоимость пути

		// для проверки проходимости по диагонали
		//                           4     5     6     7
		static int check_diag[] = { 0,2,  1,3,  3,0,  2,1 };

		for( int i = 0; i < 8; ++i )
		{
			if( i > 3 ) // проверка проходимости по диагонали
			if( !CheckCell(field(cn.GetX() + per_x[check_diag[(i-4)*2  ]],
			                     cn.GetY() + per_y[check_diag[(i-4)*2  ]])) ||
			    !CheckCell(field(cn.GetX() + per_x[check_diag[(i-4)*2+1]],
			                     cn.GetY() + per_y[check_diag[(i-4)*2+1]])) )
			{
				continue;
			}


			FieldCell &next = field(cn.GetX() + per_x[i], cn.GetY() + per_y[i]);
			if( CheckCell(next) )
			{
				// увеличение стоимости пути при пробивании сквозь стены
				float dist_mult = 1;
				if( 1 == next.Properties() )
					dist_mult = ws->fDistanceMultipler;

				if( !next.IsChecked() )
				{
					// On approach prefer a short detour behind a wall to an
					// exposed lane. Once in range, take the shortest firing route.
					if( cover )
					{
						const vec2d point(next.GetX() * CELL_SIZE, next.GetY() * CELL_SIZE);
						const vec2d threat(dst_x, dst_y);
						if( (point - threat).sqr() > ws->fAttackRadius_max * ws->fAttackRadius_max &&
							g_level->HasLineOfSight(threat, point) )
							dist_mult += 1.5f;
					}
					next._prevCell  = &cn;
					next.UpdatePath(cn.Before() + dist[i] * dist_mult, end_x, end_y);
					next.Check();
					//-----------------
					if( next.Total() < max_depth )
						open.push(RefFieldCell(next));
				}

				// next part of code causes assertions in <algorithm> because
				// it can modify cells that are being stored in "open" queue

				//else if( next._before > cn._before + dist[i] * dist_mult )
				//{
				//	next._before = cn._before + dist[i] * dist_mult;
				//	next._prevCell  = &cn;
				//	//-----------------
				//	if( next.Total() < max_depth )
				//		open.push(RefFieldCell(next));
				//}
			}
		}
	}

	if( field(end_x, end_y).IsChecked() )
	{
		// путь найден
		const FieldCell *cell = &field(end_x, end_y);
		float distance = cell->Before();

		if( !bTest )
		{
			//
			// создание нового пути
			//

			ClearPath();

			PathNode node;

			node.coord.x = dst_x; node.coord.y = dst_y;
			_path.push_front(node);

			cell = cell->_prevCell;
			while( NULL != cell )
			{
				node.coord.x = (float) (cell->GetX() * CELL_SIZE);
				node.coord.y = (float) (cell->GetY() * CELL_SIZE);
				_path.push_front(node);

				for( int i = 0; i < cell->GetObjectsCount(); ++i )
				{
					assert(GetVehicle()->GetWeapon());
					assert(cell->Properties() > 0);

					GC_RigidBodyStatic *object = cell->GetObject(i);

					//
					// этот блок запрещает мочить свои стационарки.
					//  (не самая лучшая реализация)
					//
					if( GetTeam() && _level > 0 )
					{
						GC_Turret *pIsTurret = dynamic_cast<GC_Turret*>(object);
						if( pIsTurret && (pIsTurret->_team == GetTeam()) )
						{
							continue;
						}
					}
					_attackList.push_front(WrapRawPtr(object));
				}

				cell = cell->_prevCell;
			}
		}

		return distance;
	}

	// путь не найден
	return -1;
}

void GC_PlayerAI::SmoothPath()
{
	if( _path.size() < 4 ) 
		return;

	int init_size = _path.size();

	vec2d vn[4];
	std::list<PathNode>::iterator it[4], tmp;

	//
	// сглаживание углов
	//
	if( _path.size() > 4 )
	{
		it[1] = _path.begin();
		it[0] = it[1]++;
		while( it[1] != _path.end() )
		{
			PathNode new_node;
			new_node.coord = (it[0]->coord + it[1]->coord) * 0.5f;
			assert(new_node.coord.x > 0 && new_node.coord.y > 0);
			_path.insert(it[1], new_node);
			if( it[0] != _path.begin() )
				_path.erase(it[0]);
			it[0] = it[1]++;
		}
	}


	//
	// интерполяция сплайном
	//

	tmp = _path.begin();
	for( int i = 0; i < 4; ++i )
	{
		it[i] = tmp++;
		vn[i] = it[i]->coord;
		assert(vn[i].x > 0 && vn[i].y > 0);
	}

	for(;;)
	{
		PathNode new_node;

		for( int i = 1; i < 4; ++i )
		{
			CatmullRom(vn[0], vn[1], vn[2], vn[3], new_node.coord, (float) i / 4.0f);
			assert(new_node.coord.x > 0 && new_node.coord.y > 0);
			_path.insert(it[2], new_node);
		}

		for( int i = 0; i < 3; ++i )
		{
			it[i] = it[i+1];
			vn[i] = vn[i+1];
		}

		if( ++it[3] == _path.end() )
			break;

		vn[3] = it[3]->coord;
	}
}

std::list<GC_PlayerAI::PathNode>::const_iterator GC_PlayerAI::FindNearPathNode(
	const vec2d &pos, vec2d *projection, float *offset) const
{
	assert(!_path.empty());
	std::list<PathNode>::const_iterator it = _path.begin(), result = it;
	float rr_min = (it->coord - pos).sqr();
	while( ++it != _path.end() )
	{
		float rr = (it->coord - pos).sqr();
		if( rr <= rr_min )
		{
			result = it;
			rr_min = rr;
		}
	}

	assert(_path.end() != result);

	if( projection )
	{
		vec2d dev = pos - result->coord;

		float prevL = -1;
		float nextL = -1;

		vec2d prevPos;
		vec2d nextPos;

		vec2d nextDir;
		vec2d prevDir;

		float nextDir2;
		float nextDot;

		float prevDir2;
		float prevDot;

		std::list<PathNode>::const_iterator prevIt = result;
		if( _path.begin() != result )
		{
			--prevIt;
			prevDir  = prevIt->coord - result->coord;
			prevDir2 = prevDir.sqr();
			prevDot  = prevDir * dev;
			prevL    = prevDot / sqrtf(prevDir2);
		}

		std::list<PathNode>::const_iterator nextIt = result; ++nextIt;
		if( _path.end() != nextIt )
		{
			nextDir  = nextIt->coord - result->coord;
			nextDir2 = nextDir.sqr();
			nextDot  = nextDir * dev;
			nextL    = nextDot / sqrtf(nextDir2);
		}

		if( prevL > 0 && prevL > nextL )
		{
			vec2d d = prevDir * (prevDot / prevDir2);
			prevPos  = result->coord + d;
			*projection = prevPos;
//			result = prevIt;
			if( offset ) 
			{
				*offset = d.len();
			}
		}
		else
		if( nextL > 0 && nextL > prevL )
		{
			vec2d d = nextDir * (nextDot / nextDir2);
			nextPos  = result->coord + d;
			*projection = nextPos;
			if( offset )
			{
				*offset = -d.len();
			}
		}
		else
		{
			*projection = result->coord;
			if( offset )
			{
				*offset = 0;
			}
		}
	}

	return result;
}

void GC_PlayerAI::ClearPath()
{
	_path.clear();
	_attackList.clear();
}

void GC_PlayerAI::RotateTo(VehicleState *pState, const vec2d &x, bool bForv, bool bBack)
{
	assert(!_isnan(x.x) && !_isnan(x.y));
	assert(_finite(x.x) && _finite(x.y));
	assert(GetVehicle());

	vec2d tmp = x - GetVehicle()->GetPos();
	tmp.Normalize();

	float cosDiff = tmp * GetVehicle()->GetDirection();
	float minDiff = std::cos(MIN_PATH_ANGLE);

	pState->_bState_MoveForward = cosDiff > minDiff && bForv;
	pState->_bState_MoveBack = cosDiff > minDiff && bBack;

	pState->_bExplicitBody = true;
	pState->_fBodyAngle = tmp.Angle();
}

void GC_PlayerAI::TowerTo(VehicleState *pState, const vec2d &x, bool bFire, const AIWEAPSETTINGS *ws)
{
	assert(GetVehicle());
	assert(GetVehicle()->GetWeapon());

	vec2d tmp = x - GetVehicle()->GetPos();
	if( tmp.sqr() > 0 )
	{
		tmp.Normalize();
		tmp = Vec2dAddDirection(tmp, vec2d(_currentOffset));
		float cosDiff = tmp * GetVehicle()->GetWeapon()->GetDirectionReal();
		pState->_bState_Fire = bFire && cosDiff >= ws->fMaxAttackAngleCos;
		pState->_bExplicitTower = true;
		pState->_fTowerAngle = Vec2dSubDirection(tmp, GetVehicle()->GetDirection()).Angle() - GetVehicle()->GetSpinup();
		assert(!_isnan(pState->_fTowerAngle) && _finite(pState->_fTowerAngle));
	}
	else
	{
		pState->_bState_Fire = bFire;
		pState->_bExplicitTower = false;
		pState->_fTowerAngle = 0;
		pState->_bState_TowerLeft = false;
		pState->_bState_TowerRight = false;
		pState->_bState_TowerCenter = false;
	}
}

// оценка полезности атаки данной цели
AIPRIORITY GC_PlayerAI::GetTargetRate(GC_Vehicle *target)
{
	assert(target);
	assert(GetVehicle());
	assert(GetVehicle()->GetWeapon());

	if( !target->GetOwner() ||
		(0 != target->GetOwner()->GetTeam() && target->GetOwner()->GetTeam() == GetTeam()) )
	{
		return AIP_NOTREQUIRED; // своих и буздушных не атакуем
	}

	AIPRIORITY p = AIP_NORMAL;

	p += AIP_NORMAL * (GetVehicle()->GetHealth() / GetVehicle()->GetHealthMax());
	p -= AIP_NORMAL * (target->GetHealth() / target->GetHealthMax());

	return p;
}

// return TRUE еслт цель найдена
bool GC_PlayerAI::FindTarget(/*out*/ AIITEMINFO &info, const AIWEAPSETTINGS *ws)
{
	if( !GetVehicle()->GetWeapon() ) return FALSE;

	AIPRIORITY optimal = AIP_NOTREQUIRED;
	GC_Vehicle *pOptTarget = NULL;

	std::vector<TargetDesc> targets;

	//
	// проверяем цели
	//

	FOREACH( g_level->GetList(LIST_vehicles), GC_Vehicle, object )
	{
		if( !object->GetOwner() ||
			(0 != object->GetOwner()->GetTeam() && object->GetOwner()->GetTeam() == GetTeam()) )
		{
			continue;
		}

		if( !object->IsKilled() && object != GetVehicle() &&
			InBotView(GetVehicle()->GetPos(), object->GetPos()) )
		{
			constexpr float sight = AI_MAX_SIGHT * CELL_SIZE * BOT_VIEW_SCALE;
			if( (GetVehicle()->GetPos() - object->GetPos()).sqr() < sight * sight )
			{
				GC_RigidBodyStatic *pObstacle = static_cast<GC_RigidBodyStatic*>(
					g_level->TraceNearest(g_level->grid_rigid_s, GetVehicle(),
					GetVehicle()->GetPos(), object->GetPos() - GetVehicle()->GetPos()) );

				TargetDesc td;
				td.target = object;
				td.bIsVisible = (NULL == pObstacle || pObstacle == object);

				targets.push_back(td);
			}
		}
	}

	for( size_t i = 0; i < targets.size(); ++i )
	{
		float l;
		if( targets[i].bIsVisible )
			l = (targets[i].target->GetPos() - GetVehicle()->GetPos()).len() / CELL_SIZE;
		else
			l = CreatePath( targets[i].target->GetPos().x,
			                targets[i].target->GetPos().y, AI_MAX_DEPTH, true, ws );

        if( l >= 0 )
		{
			AIPRIORITY p = GetTargetRate(targets[i].target) - AIP_NORMAL * l / AI_MAX_DEPTH;

			if( p > optimal )
			{
				optimal = p;
				pOptTarget = targets[i].target;
			}
		}
	}

	info.object   = WrapRawPtr(pOptTarget);
	info.priority = optimal;

	return optimal > AIP_NOTREQUIRED;
}

bool GC_PlayerAI::FindItem(/*out*/ AIITEMINFO &info, const AIWEAPSETTINGS *ws)
{
	std::vector<GC_Pickup *> applicants;

	PtrList<ObjectList> receive;
	FRECT rt = {
		(GetVehicle()->GetPos().x - AI_MAX_SIGHT * CELL_SIZE) / LOCATION_SIZE,
		(GetVehicle()->GetPos().y - AI_MAX_SIGHT * CELL_SIZE) / LOCATION_SIZE,
		(GetVehicle()->GetPos().x + AI_MAX_SIGHT * CELL_SIZE) / LOCATION_SIZE,
		(GetVehicle()->GetPos().y + AI_MAX_SIGHT * CELL_SIZE) / LOCATION_SIZE};

	g_level->grid_pickup.OverlapRect(receive, rt);
	for( PtrList<ObjectList>::iterator i = receive.begin(); i != receive.end(); ++i )
	{
		ObjectList::iterator it = (*i)->begin();
		for(; it != (*i)->end(); ++it )
		{
			GC_Pickup *pItem = (GC_Pickup *) *it;
			if( pItem->GetCarrier() || !pItem->GetVisible() || pItem->IsKilled() ) 
			{
				continue;
			}

			if( InBotView(GetVehicle()->GetPos(), pItem->GetPos()) &&
				(GetVehicle()->GetPos() - pItem->GetPos()).sqr() <
				(AI_MAX_SIGHT * CELL_SIZE) * (AI_MAX_SIGHT * CELL_SIZE) )
			{
				applicants.push_back(pItem);
			}
		}
	}


	AIPRIORITY optimal  = AIP_NOTREQUIRED;
	GC_Pickup *pOptItem = NULL;

	if( !applicants.empty() )
	{
		GC_Pickup *items[2] = {
			GetRawPtr(_pickupCurrent),
			applicants[g_level->net_rand() % applicants.size()]
		};
		for( int i = 0; i < 2; ++i )
		{
			if( NULL == items[i] ) continue;
			assert(!items[i]->IsKilled());
			assert(items[i]->GetVisible());
			if( items[i]->GetCarrier() ) continue;
			float l = CreatePath(items[i]->GetPos().x, items[i]->GetPos().y, AI_MAX_DEPTH, true, ws);
			if( l >= 0 )
			{
				AIPRIORITY p = items[i]->GetPriority(GetVehicle()) - AIP_NORMAL * l / AI_MAX_DEPTH;
				if( items[i]->GetType() == _favoriteWeaponType )
				{
					if( GetVehicle()->GetWeapon()
						&& _favoriteWeaponType != GetVehicle()->GetWeapon()->GetType()
						&& !GetVehicle()->GetWeapon()->GetAdvanced() )
					{
						p += AIP_WEAPON_FAVORITE;
					}
				}
				if( p > optimal )
				{
					pOptItem = items[i];
					optimal = p;
				}
			}
		}
	}

	info.object   = WrapRawPtr(pOptItem);
	info.priority = optimal;

	return optimal > AIP_NOTREQUIRED;
}

void GC_PlayerAI::SelectFavoriteWeapon()
{
	int wcount = 0;
	for( int i = 0; i < ObjectTypes::GetTypeCount(); ++i )
	{
		ObjectType type = ObjectTypes::GetTypeByIndex(i);
		const char *name = ObjectTypes::GetTypeName(type);
		if( name == strstr(name, "weap_") )
		{
			if( 0 == g_level->net_rand() % ++wcount )
			{
				_favoriteWeaponType = type;
			}
		}
	}
}

// вычисление координат мнимой цели для стрельбы на опережение
void GC_PlayerAI::CalcOutstrip(GC_Vehicle *target, float Vp, vec2d &fake)
{
	ASSERT_TYPE(target, GC_Vehicle);
	float Vt = target->_lv.len();
	if( Vt < Vp )
	{
		float c = target->GetDirection().x;
		float s = target->GetDirection().y;

		float x = (target->GetPos().x - GetVehicle()->GetPos().x) * c +
		          (target->GetPos().y - GetVehicle()->GetPos().y) * s;
		float y = (target->GetPos().y - GetVehicle()->GetPos().y) * c -
		          (target->GetPos().x - GetVehicle()->GetPos().x) * s;

		float fx = x + Vt * (x * Vt + sqrt(Vp*Vp * (y*y + x*x) - Vt*Vt * y*y)) / (Vp*Vp - Vt*Vt);

		fake.x = GetVehicle()->GetPos().x + fx * c - y * s;
		fake.y = GetVehicle()->GetPos().y + fx * s + y * c;
		fake.x = __max(0, __min(g_level->_sx, fake.x));
		fake.y = __max(0, __min(g_level->_sy, fake.y));
	}
	else
	{
		fake = GetVehicle()->GetPos();
	}
}

void GC_PlayerAI::SetL1(aiState_l1 new_state)
{
#ifdef _DEBUG
	if( _aiState_l1 == new_state )
		return;

	switch (new_state)
	{
	case L1_PATH_END:
//		REPORT("AI switch to L1_PATH_END\n");
		break;
	case L1_STICK:
//		REPORT("AI switch to L1_STICK\n");
		break;
	case L1_NONE:
//		REPORT("AI switch to L1_NONE\n");
		break;
	default:
//		REPORT("AI switch to L1<unknown>\n");
		assert(false);
	}
#endif

	_aiState_l1 = new_state;
}

void GC_PlayerAI::SetL2(aiState_l2 new_state)
{
#ifdef _DEBUG
	if( _aiState_l2 == new_state )
		return;

	switch (new_state)
	{
	case L2_PATH_SELECT:
//		REPORT("AI switch to L2_PATH_SELECT\n");
		break;
	case L2_PICKUP:
//		REPORT("AI switch to L2_PICKUP\n");
		break;
	case L2_ATTACK:
		assert(_target);
//		REPORT("AI switch to L2_ATTACK\n");
		break;
	default:
//		REPORT("AI switch to L2<unknown>\n");
		assert(0);
	}
#endif

	_aiState_l2 = new_state;
}

// выбор действия
void GC_PlayerAI::SelectBattleAction(const AIWEAPSETTINGS *ws)
{
	auto *tank = GetVehicle();
	const vec2d pos = tank->GetPos();
	// A stack may have been pushed onto a route we are about to reuse.
	if (!_path.empty())
	{
		auto it = FindNearPathNode(pos, nullptr, nullptr);
		for (++it; it != _path.end() && (it->coord-pos).sqr() <= 36*CELL_SIZE*CELL_SIZE; ++it)
		{
			const int x = GRID_ALIGN(int(it->coord.x), CELL_SIZE);
			const int y = GRID_ALIGN(int(it->coord.y), CELL_SIZE);
			if (g_level->_field(x,y)._crateCount)
			{
				ClearPath();
				break;
			}
		}
	}
	auto *weapon = tank->GetWeapon();
	const int current = GC_Vehicle::AmmoIndex(weapon);
	const bool loaded = current >= 0 && tank->battleAmmo[current] > 0;
	const bool low = !loaded || tank->battleAmmo[current] * 4 <= GC_Vehicle::AmmoPack(current);
	const bool canFight = loaded && !g_level->BattleTruce();
	const bool ram = dynamic_cast<GC_Weap_Ram*>(weapon) != nullptr;
	const bool closeRange = ram || dynamic_cast<GC_Weap_Minigun*>(weapon) || dynamic_cast<GC_Weap_Zippo*>(weapon);

	// A short-range weapon can track a visible target before entering firing range.
	GC_Vehicle *enemy = nullptr;
	if (canFight)
	{
		const float range = closeRange ? std::max(ws->fAttackRadius_max, 13.0f * CELL_SIZE) : ws->fAttackRadius_max;
		// Finite weapons can now reach past 30 cells. IsTargetVisible still
		// enforces the shared field of view and line of sight.
		float nearest = range == FLT_MAX ? AI_MAX_SIGHT * CELL_SIZE * BOT_VIEW_SCALE : range;
		FOREACH(g_level->GetList(LIST_vehicles), GC_Vehicle, other)
		{
			if (other == tank || other->IsKilled() || !other->GetOwner()) continue;
			const float distance = (other->GetPos() - pos).len();
			if (distance > nearest || !IsTargetVisible(other)) continue;
			nearest = distance;
			enemy = other;
		}
	}
	if (enemy) LockTarget(WrapRawPtr(enemy));
	else FreeTarget();

	const auto area = g_level->BattleArea();
	const vec2d center((area.left+area.right)/2, (area.top+area.bottom)/2);
	const float radius = (area.right-area.left)/2;
	auto margin = [&](const vec2d &point)
	{
		return radius - std::max(fabsf(point.x - center.x), fabsf(point.y - center.y));
	};
	const bool shrinking = g_level->BattleInset() > 0;
	const float buffer = std::min((shrinking ? 14.0f : 8.0f) * CELL_SIZE, radius * 0.3f);
	const bool escaping = margin(pos) < buffer;
	const float lootMargin = shrinking || escaping ? buffer : buffer * 0.5f;
	auto move = [&](const vec2d &dest, GC_Pickup *item)
	{
		if (CreatePath(dest.x, dest.y, AI_MAX_DEPTH, false, ws) < 0) return false;
		SmoothPath();
		_pickupCurrent = WrapRawPtr(item);
		SetL2(item ? L2_PICKUP : L2_PATH_SELECT);
		SetL1(L1_NONE);
		return true;
	};

	// Keep aiming while capturing. Give unarmed bots time to rearm before
	// the last rush, and do not let the ram boost carry a defender away.
	if (g_level->BattleFlagActive() && (loaded || controlsBattleFlag || g_level->_time >= Level::BattleDuration-15))
	{
		if (ram && enemy && (enemy->GetPos()-center).sqr() > Level::BattleFlagRadius*Level::BattleFlagRadius)
			FreeTarget();
		if ((center-pos).sqr() <= Level::BattleFlagRadius*Level::BattleFlagRadius)
		{
			_pickupCurrent = nullptr;
			ClearPath();
			_arrivalPoint = pos;
			_backTime = 0;
			return;
		}
		if (!_pickupCurrent && !_path.empty() && (_path.back().coord-center).sqr() < 1) return;
		if (move(center,nullptr)) return;
	}

	// Follow a moving target through the driving grid (water can be shot across).
	// Reuse the route until the opponent has moved at least one tile.
	if (enemy && closeRange && !escaping && margin(enemy->GetPos()) >= buffer &&
		g_level->_time >= _battleExploreUntil && (ram || tank->GetHealth() >= 150) &&
		(ram || (enemy->GetPos() - pos).len() > ws->fAttackRadius_max * 0.6f))
	{
		const vec2d dest = enemy->GetPos();
		if (!_pickupCurrent && !_path.empty() && (_path.back().coord - dest).sqr() < CELL_SIZE*CELL_SIZE) return;
		if (move(dest, nullptr)) return;
	}
	// A ram's trigger accelerates the tank. Never boost away from an escape route.
	if (ram) FreeTarget();

	// Prefer a usable gun when empty. Check every nearby supply, keeping a
	// small preference for the current route so competing goals do not alternate.
	struct Supply { float cost; GC_Pickup *item; };
	std::vector<Supply> supplies;
	FOREACH(g_level->GetList(LIST_pickups), GC_Pickup, item)
	{
		if (g_level->_time < _battleExploreUntil) break;
		if (item->IsKilled() || item->GetCarrier() || !item->GetVisible()) continue;
		const vec2d dest = item->GetPos();
		if (!InBotView(pos, dest) || margin(dest) < lootMargin) continue;
		float cost = (dest - pos).len() / CELL_SIZE;
		if (cost > AI_MAX_SIGHT) continue;
		if (auto *gun = dynamic_cast<GC_Weapon*>(item))
		{
			const int slot = GC_Vehicle::AmmoIndex(gun);
			if (slot < 0 || (!gun->battlePack && tank->battleAmmo[slot] == 0)) continue;
			if (!loaded) cost -= 24;
			else if (slot == current)
			{
				if (!gun->battlePack) continue;
				cost -= low ? 12 : 5;
			}
			else if (!low && (!closeRange || enemy)) continue;
		}
		else if (dynamic_cast<GC_pu_Ammo*>(item))
			cost -= low && weapon ? 14 : 4;
		else if (dynamic_cast<GC_pu_Health*>(item) && tank->GetHealth() < 150)
			cost -= 14;
		if (item == GetRawPtr(_pickupCurrent)) cost -= 3;
		supplies.push_back({cost,item});
	}
	std::stable_sort(supplies.begin(), supplies.end(),
		[](const Supply &a, const Supply &b) { return a.cost < b.cost; });
	for (const auto &supply : supplies)
	{
		if (supply.item == GetRawPtr(_pickupCurrent) && !_path.empty()) return;
		if (move(supply.item->GetPos(), supply.item)) return;
	}

	// The radio beacon is public, even when the crate is outside visual range.
	if (!escaping && g_level->_time >= _battleExploreUntil)
	{
		for (size_t i = 0; i < std::size(g_level->drops); ++i)
		{
			const auto &drop = g_level->drops[i];
			if (!g_level->IsDropMarked(i, checkedDrops) || margin(drop.pos) < buffer) continue;
			const float distance = (pos-drop.pos).len();
			if (distance < CELL_SIZE || distance > 36*CELL_SIZE) continue;
			if (!_path.empty() && (_path.back().coord-drop.pos).sqr() < 1) return;
			if (move(drop.pos, nullptr)) return;
		}
	}

	// Explore a fresh lane when the surroundings are empty. Keep a safe
	// route until arrival, and turn inland before the next ring reaches it.
	if (!_pickupCurrent && !_path.empty() && margin(_path.back().coord) >= buffer) return;
	const float reach = std::min(radius - buffer, 20.0f * CELL_SIZE);
	for (int attempt = 0; attempt < 5; ++attempt)
	{
		vec2d delta = g_level->net_vrand(reach * (0.6f + g_level->net_frand(0.4f)));
		if (escaping) delta = (center - pos).Normalize() * reach + delta * 0.55f;
		const float span = radius - buffer;
		const vec2d dest(std::clamp(pos.x + delta.x, center.x - span, center.x + span),
						 std::clamp(pos.y + delta.y, center.y - span, center.y + span));
		if ((dest - pos).len() > reach * 0.35f && move(dest, nullptr)) return;
	}
	_pickupCurrent = nullptr;
	ClearPath();
	_arrivalPoint = pos;
}

void GC_PlayerAI::ProcessAction(const AIWEAPSETTINGS *ws)
{
	AIITEMINFO ii_item;
	FindItem(ii_item, ws);

	AIITEMINFO ii_target;
	if( FindTarget(ii_target, ws) )
	{
		LockTarget(SafePtrCast<GC_RigidBodyStatic>(ii_target.object));

		if( ii_target.priority > ii_item.priority )
		{
			if( CreatePath(_target->GetPos().x, _target->GetPos().y, AI_MAX_DEPTH, false, ws) > 0 )
			{
				SmoothPath();
			}
			_pickupCurrent = NULL;
			SetL2(L2_ATTACK);
			SetL1(L1_NONE);
		}
		else
		{
			Pickup(GetRawPtr(SafePtrCast<GC_Pickup>(ii_item.object)));
		}
	}
	else
	{
		FreeTarget();

		if( ii_item.priority > AIP_NOTREQUIRED )
		{
			assert(ii_item.object);
			if( _pickupCurrent != ii_item.object )
			{
				if( CreatePath(ii_item.object->GetPos().x, ii_item.object->GetPos().y,
				               AI_MAX_DEPTH, false, ws) > 0 )
				{
					SmoothPath();
				}
				_pickupCurrent = SafePtrCast<GC_Pickup>(ii_item.object);
			}
			SetL2(L2_PICKUP);
			SetL1(L1_NONE);
		}
		else
		{
			_pickupCurrent = NULL;
			SetL2(L2_PATH_SELECT);
		}
	}
}

namespace
{
	// Player objects inherit their flags directly from GC_Object. The flags
	// travel in snapshots, so a bot won't revisit an empty room after a load.
	constexpr DWORD ScoutedRoom = GC_FLAG_OBJECT_;
	constexpr DWORD CheckedHealth = GC_FLAG_OBJECT_ << 1;
	constexpr DWORD CheckedFarHealth = GC_FLAG_OBJECT_ << 2;

	// Fortress Trails: save the starting lane until the tank crosses the moat.
	constexpr DWORD TrailLane = GC_FLAG_OBJECT_ << 3;
	constexpr DWORD TrailMask = TrailLane * 7;
	constexpr int TrailGates[] = {16, 37, 56, 75, 96};

	int BridgeWeaponRank(GC_Weapon *gun)
	{
		if( dynamic_cast<GC_Weap_Gauss*>(gun) ) return 5;
		if( dynamic_cast<GC_Weap_Cannon*>(gun) || dynamic_cast<GC_Weap_RocketLauncher*>(gun) ) return 4;
		if( dynamic_cast<GC_Weap_Plazma*>(gun) || dynamic_cast<GC_Weap_Ripper*>(gun) ) return 3;
		if( dynamic_cast<GC_Weap_Minigun*>(gun) || dynamic_cast<GC_Weap_Ram*>(gun) ) return 1;
		return 2;
	}
}

// On Kopateli the nearest enemy may be several tunnels away. Rank goals in
// cells first, then run the path finder until a reachable goal is found.
bool GC_PlayerAI::SelectDiggersAction(const AIWEAPSETTINGS *ws)
{
	struct Goal
	{
		float cost;
		GC_Actor *actor;
	};
	std::vector<Goal> goals;
	auto *tank = GetVehicle();
	auto *weapon = tank->GetWeapon();
	const bool ram = dynamic_cast<GC_Weap_Ram*>(weapon) != nullptr;
	const vec2d pos = tank->GetPos();
	const bool bridges = g_level->bridges.round && !g_level->IsFortressMap();
	const bool trails = g_level->bridges.round && g_level->FindObject("fortress_trails");
	const bool tactical = bridges || trails;
	const float health = tank->GetHealth() / tank->GetHealthMax();
	bool shielded = false;
	if( tactical )
	{
		FOREACH(g_level->GetList(LIST_pickups), GC_Pickup, pickup)
			if( !pickup->IsKilled() && pickup->GetCarrier() == tank && dynamic_cast<GC_pu_Shield*>(pickup) )
				shielded = true;
	}
	float nearestEnemy = FLT_MAX;
	if( weapon )
	{
		FOREACH(g_level->GetList(LIST_vehicles), GC_Vehicle, other)
		{
			if( other == tank || other->IsKilled() || !other->GetOwner() ||
				(GetTeam() && other->GetOwner()->GetTeam() == GetTeam()) ) continue;
			if( !InBotView(pos, other->GetPos()) ) continue;
			if( tactical && !g_level->HasLineOfSight(pos, other->GetPos()) ) continue;

			// Prefer a nearby finish and avoid switching between similar targets.
			float cost = (other->GetPos() - pos).len() / CELL_SIZE;
			nearestEnemy = std::min(nearestEnemy, cost);
			cost -= 5 * (1 - other->GetHealth() / other->GetHealthMax());
			if( other == GetRawPtr(_target) ) cost -= 3;
			goals.push_back({cost, other});
		}
	}

	FOREACH(g_level->GetList(LIST_pickups), GC_Pickup, item)
	{
		if( item->IsKilled() || item->GetCarrier() || !item->GetVisible() ) continue;
		const float distance = (item->GetPos() - pos).len() / CELL_SIZE;
		if( distance > AI_MAX_SIGHT || !InBotView(pos, item->GetPos()) ) continue;
		if( tactical && !g_level->HasLineOfSight(pos, item->GetPos()) ) continue;
		float cost = distance;
		if( !weapon )
		{
			if( !dynamic_cast<GC_Weapon*>(item) ) continue;
			if( dynamic_cast<GC_Weap_Ram*>(item) ) cost -= 3;
			if( g_level->bridges.round )
			{
				// Let each bot take the weapon in its lane. A teammate's
				// choice is still available if it is the only one reachable.
				if( distance > 0.1f )
					cost += 2.5f * (1 - tank->GetDirection() * (item->GetPos()-pos) / (distance*CELL_SIZE));
				FOREACH(g_level->GetList(LIST_players), GC_Player, player)
				{
					if( player == this || player->IsKilled() || player->GetTeam() != GetTeam() ) continue;
					auto ally = dynamic_cast<GC_PlayerAI*>(player);
					if( ally && GetRawPtr(ally->_pickupCurrent) == item )
					{
						cost += 6;
						break;
					}
				}
			}
		}
		else if( tactical )
		{
			if( dynamic_cast<GC_pu_Health*>(item) && health < 0.8f )
				cost -= health < 0.45f ? 16 : 7;
			else if( dynamic_cast<GC_pu_Shield*>(item) && !shielded )
				cost -= health < 0.65f ? 14 : 6;
			else if( dynamic_cast<GC_pu_Booster*>(item) && !weapon->GetAdvanced() )
				cost -= 4;
			else if( dynamic_cast<GC_pu_Shock*>(item) && nearestEnemy < 12 )
				cost -= 4;
			else if( auto gun = dynamic_cast<GC_Weapon*>(item) )
			{
				int gain = BridgeWeaponRank(gun) - BridgeWeaponRank(weapon);
				if( weapon->GetAdvanced() ) gain -= 2;
				if( gain <= 0 ) continue;
				cost -= 3 * gain;
			}
			else continue;

			// Don't send the entire squad after one single-use pickup.
			FOREACH(g_level->GetList(LIST_players), GC_Player, player)
			{
				auto ally = dynamic_cast<GC_PlayerAI*>(player);
				if( ally && ally != this && !ally->IsKilled() && ally->GetTeam() == GetTeam() &&
					GetRawPtr(ally->_pickupCurrent) == item ) { cost += 20; break; }
			}
			if( cost >= 20 ) continue;
		}
		else if( dynamic_cast<GC_pu_Health*>(item) && tank->GetHealth() < 0.65f * tank->GetHealthMax() )
			cost -= 5;
		else if( dynamic_cast<GC_pu_Booster*>(item) && !weapon->GetAdvanced() && distance <= 8 )
			cost += 3;
		else if( ram && !weapon->GetAdvanced() && distance <= 4 && nearestEnemy > 5 && nearestEnemy < 16 &&
			dynamic_cast<GC_Weapon*>(item) && !dynamic_cast<GC_Weap_Ram*>(item) )
			cost += item->GetType() == _favoriteWeaponType ? 0 : 3;
		else if( !ram && nearestEnemy > 16 && dynamic_cast<GC_Weap_Ram*>(item) )
			cost += 6;
		else
			continue;
		if( item == GetRawPtr(_pickupCurrent) ) cost -= 2;
		goals.push_back({cost, item});
	}

	std::stable_sort(goals.begin(), goals.end(), [](const Goal &a, const Goal &b) { return a.cost < b.cost; });
	const float mapSpan = (g_level->_sx + g_level->_sy) / CELL_SIZE;
	const float budget = weapon ? mapSpan * ws->fDistanceMultipler : AI_MAX_DEPTH;
	for( const Goal &goal : goals )
	{
		const vec2d dest = goal.actor->GetPos();
		auto *item = dynamic_cast<GC_Pickup*>(goal.actor);
		// Break off a distant fight if a nearby medical room is still unchecked.
		if( bridges && !item && health < 0.45f && !shielded && nearestEnemy > 7 &&
			PlanBridgeRoom(ws, budget, health, true) ) return true;
		const bool sameGoal = item ? item == GetRawPtr(_pickupCurrent) : goal.actor == GetRawPtr(_target);
		if( sameGoal && !_path.empty() && (_path.back().coord - dest).sqr() < CELL_SIZE*CELL_SIZE )
			return true;

		const bool cover = tactical && !item && dynamic_cast<GC_Weap_Minigun*>(weapon) &&
			(dest - pos).sqr() > ws->fAttackRadius_max * ws->fAttackRadius_max;
		if( CreatePath(dest.x, dest.y, budget, false, ws, cover) < 0 ) continue;
		if( !ram ) SmoothPath();
		_pickupCurrent = WrapRawPtr(item);
		if( item )
			FreeTarget();
		else
			LockTarget(WrapRawPtr(static_cast<GC_RigidBodyStatic*>(goal.actor)));
		SetL2(item ? L2_PICKUP : L2_ATTACK);
		SetL1(L1_NONE);
		return true;
	}

	if( bridges && weapon && PlanBridgeRoom(ws, budget, health, false) ) return true;

	const bool fortress = g_level->bridges.round && g_level->IsFortressMap();
	if( fortress && weapon && GetTeam() == Level::FortressAttackers )
	{
		if( trails && CheckFlags(TrailMask) )
		{
			// A temporary waypoint leaves the final attack up to the normal
			// fortress logic. Rejoin it after a skirmish or a detour for loot.
			const int lane = (GetFlags() & TrailMask) / TrailLane - 1;
			if( pos.x > 49 * CELL_SIZE && lane >= 0 && lane < _countof(TrailGates) &&
				g_level->bridges.remaining > Level::BridgeMatch::RoundSeconds - 50 )
			{
				const vec2d gate(47.5f * CELL_SIZE, (TrailGates[lane] + 0.5f) * CELL_SIZE);
				if( !_path.empty() && (_path.back().coord - gate).sqr() < 1 ) return true;
				if( CreatePath(gate.x, gate.y, budget, false, ws) >= 0 )
				{
					SmoothPath();
					FreeTarget();
					_pickupCurrent = nullptr;
					SetL2(L2_PATH_SELECT);
					SetL1(L1_NONE);
					return true;
				}
			}
			SetFlags(TrailMask, false);
		}
		if( auto *objective = g_level->GetFortressObjective() )
		{
			if( objective == GetRawPtr(_target) && !_path.empty() ) return true;
			const vec2d dest = objective->GetPos();
			if( CreatePath(dest.x, dest.y, std::max(mapSpan, budget), false, ws) >= 0 )
			{
				if( !ram ) SmoothPath();
				_pickupCurrent = nullptr;
				LockTarget(WrapRawPtr(objective));
				SetL2(L2_ATTACK);
				SetL1(L1_NONE);
				return true;
			}
		}
	}

	// Patrol between known bases when the bridges are quiet. Keep following
	// a planned route until a visible enemy or pickup takes priority.
	if( g_level->bridges.round )
	{
		FreeTarget();
		_pickupCurrent = nullptr;
		SetL2(L2_PATH_SELECT);
		if( !_path.empty() && _aiState_l1 == L1_NONE ) return true;
		std::vector<vec2d> destinations;
		const float halfMap = g_level->_sx * 0.5f;
		FOREACH(g_level->GetList(LIST_respawns), GC_SpawnPoint, spawn)
			if( !spawn->IsKilled() && (fortress && GetTeam() == Level::FortressDefenders
				? spawn->_team == GetTeam() && (spawn->GetPos()-pos).sqr() > (8*CELL_SIZE)*(8*CELL_SIZE)
				: (spawn->GetPos()-pos).sqr() > halfMap*halfMap) )
				destinations.push_back(spawn->GetPos());
		if( !destinations.empty() )
		{
			const vec2d dest = destinations[g_level->net_rand() % destinations.size()];
			if( CreatePath(dest.x, dest.y, std::max(mapSpan, budget), false, ws) >= 0 )
			{
				SmoothPath();
				SetL1(L1_NONE);
				return true;
			}
		}
	}
	return false;
}

bool GC_PlayerAI::PlanBridgeRoom(const AIWEAPSETTINGS *ws, float budget, float health, bool medicalOnly)
{
	// Known room centres in make/four_bridges.py. The contents are evaluated
	// only after the doorway opens. Rotate assignments in stable roster order.
	int slot = g_level->bridges.round - 1;
	FOREACH(g_level->GetList(LIST_players), GC_Player, player)
	{
		if( player == this ) break;
		if( !player->IsKilled() && player->GetTeam() == GetTeam() && dynamic_cast<GC_PlayerAI*>(player) ) ++slot;
	}
	static const vec2d rooms[] = {
		{85,85}, {85,85}, {84.5f,62.5f}, {62.5f,84.5f},
		{46.5f,14.5f}, {14.5f,46.5f}, {62.5f,24.5f}
	};
	slot %= 8; // the eighth tank patrols a flank
	auto location = [&](vec2d tile) {
		const vec2d p = tile * CELL_SIZE;
		return GetTeam() == 1 ? p : vec2d(g_level->_sx, g_level->_sy) - p;
	};
	const vec2d pos = GetVehicle()->GetPos();
	// Either base has a medical room. Don't cross the whole map to heal.
	const vec2d homeMed = location(vec2d(38.5f,38.5f));
	const vec2d farMed = location(vec2d(131.5f,131.5f));
	const bool away = (pos - farMed).sqr() < (pos - homeMed).sqr();
	const vec2d med = away ? farMed : homeMed;
	const DWORD medFlag = away ? CheckedFarHealth : CheckedHealth;
	const bool heal = health < 0.7f && !CheckFlags(medFlag) &&
		(med - pos).sqr() < (28*CELL_SIZE)*(28*CELL_SIZE);
	if( !heal && (medicalOnly || slot >= _countof(rooms) || CheckFlags(ScoutedRoom) ||
		g_level->bridges.remaining < Level::BridgeMatch::RoundSeconds - 35) ) return false;
	const vec2d dest = heal ? med : location(rooms[slot]);
	const DWORD flag = heal ? medFlag : ScoutedRoom;
	if( (dest - pos).sqr() < CELL_SIZE*CELL_SIZE )
	{
		SetFlags(flag, true);
		ClearPath();
		return false;
	}
	if( !_path.empty() && (_path.back().coord - dest).sqr() < 1 )
	{
		FreeTarget();
		return true;
	}
	if( CreatePath(dest.x, dest.y, budget, false, ws) < 0 ) return false;
	SmoothPath();
	FreeTarget();
	_pickupCurrent = nullptr;
	SetL2(L2_PATH_SELECT);
	SetL1(L1_NONE);
	return true;
}

bool GC_PlayerAI::March(float x, float y)
{
	if( GetVehicle() )
	{
		AIWEAPSETTINGS ws;
		if( GetVehicle()->GetWeapon() )
			GetVehicle()->GetWeapon()->SetupAI(&ws);
		if( CreatePath(x, y, AI_MAX_DEPTH, false, &ws) > 0 )
		{
			SmoothPath();
			SetL1(L1_NONE);
			return true;
		}
	}
	return false;
}

bool GC_PlayerAI::Attack(GC_RigidBodyStatic *target)
{
	if( GetVehicle() && GetVehicle()->GetWeapon() )
	{
		if( target )
		{
			LockTarget(WrapRawPtr(target));
		}
		else
		{
			FreeTarget();
		}
		return true;
	}
	return false;
}


bool GC_PlayerAI::Pickup(GC_Pickup *p)
{
	assert(p);
	if( GetVehicle() )
	{
		if( _pickupCurrent != p )
		{
			AIWEAPSETTINGS ws;
			if( GetVehicle()->GetWeapon() )
				GetVehicle()->GetWeapon()->SetupAI(&ws);

			if( CreatePath(p->GetPos().x, p->GetPos().y, AI_MAX_DEPTH, false, &ws) > 0 )
			{
				SmoothPath();
				_pickupCurrent = WrapRawPtr(p);
				SetL2(L2_PICKUP);
				SetL1(L1_NONE);
				return true;
			}
		}
		else
		{
			return true;
		}
	}
	return false;
}


//Оценка ситуации, принятие решения
void GC_PlayerAI::SelectState(const AIWEAPSETTINGS *ws)
{
	assert(GetVehicle());
	if( !_isActive )
	{
		return;
	}
	

	GC_Pickup  *pItem = NULL;
	GC_Vehicle *veh = NULL;

	ProcessAction(ws);

	switch( _aiState_l2 )
	{
	case L2_PICKUP: // едем прокачиваться
	{
	} break;
	case L2_ATTACK: // атакуем игрока
	{
		assert(_target);
	} break;
	case L2_PATH_SELECT:
	{
		assert(NULL == _target);
		if( L1_STICK == _aiState_l1 || _path.empty() )
		{
			vec2d t = GetVehicle()->GetPos()
				+ g_level->net_vrand(sqrtf(g_level->net_frand(1.0f))) * (AI_MAX_SIGHT * CELL_SIZE);
			float x = __min(__max(0, t.x), g_level->_sx);
			float y = __min(__max(0, t.y), g_level->_sy);

			if( CreatePath(x, y, AI_MAX_DEPTH, false, ws) > 0 )
			{
				SmoothPath();
				SetL1(L1_NONE);
			}
			else
				ClearPath();
		}
	} break;
	}
}

void GC_PlayerAI::SetActive(bool active)
{
	_isActive = active;
}

// Исполнение принятого решения
void GC_PlayerAI::DoState(VehicleState *pVehState, const AIWEAPSETTINGS *ws, bool digging)
{
	if( L1_NONE != _aiState_l1 )
		return; // ожидание реакции на сообщение

	//
	// удаление ненужных узловых точек
	//


	static const TextureCache tex1("particle_1");
	static const TextureCache tex2("particle_2");

	/*
	_path.clear();
	PathNode p1; p1.coord.Set(100,100);
	PathNode p2; p2.coord.Set(400,400);
	PathNode p3; p3.coord.Set(800,100);
	PathNode p4; p4.coord.Set(800,400);

	_path.push_back(p1);
	_path.push_back(p2);
	_path.push_back(p3);
	_path.push_back(p4);
	*/

	vec2d brake = GetVehicle()->GetBrakingLength();
	float brake_len = brake.len();
	float brakeSqr = brake.sqr();

	vec2d currentDir = GetVehicle()->GetDirection();
	vec2d currentPos = GetVehicle()->GetPos();
	vec2d predictedPos = GetVehicle()->GetPos() + brake;

	if( !_path.empty() )
	{
		vec2d predictedProj;
		std::list<PathNode>::const_iterator predictedNodeIt = FindNearPathNode(predictedPos, &predictedProj, NULL);

		vec2d currentProj;
		float offset;
//		GC_Camera::GetWorldMousePos(currentPos);
		std::list<PathNode>::const_iterator currentNodeIt = FindNearPathNode(currentPos, &currentProj, &offset);

		// Shorten the lookahead while turning slowly at a doorway.
		float desiredProjOffsetLen = digging ? GetVehicle()->GetMaxBrakingLength() * 2 :
			std::min((g_level->IsBattleRoyale() ? 1.75f : 3.0f) * CELL_SIZE, CELL_SIZE + 1.25f * brake_len);
		vec2d desiredProjOffset;

		std::list<PathNode>::const_iterator it = currentNodeIt;
		if( offset > 0 )
		{
			vec2d d = it->coord;
			--it;
			d -= it->coord;
			offset -= d.len();
		}
		offset += __min((currentPos - currentProj).len(), desiredProjOffsetLen);
		for(;;)
		{
			vec2d d = it->coord;
			if( ++it == _path.end() )
			{
				desiredProjOffset = d;
				break;
			}
			d -= it->coord;
			float len = d.len();
			if( offset + len < desiredProjOffsetLen )
			{
				offset += len;
			}
			else
			{
				float ratio = 1 - (desiredProjOffsetLen - offset) / len;
				desiredProjOffset = it->coord + d * ratio;
				break;
			}
		}

		if( (_path.back().coord - currentPos).sqr() < CELL_SIZE*CELL_SIZE/16 )
		{
			_path.clear(); // end of path
		}
		//else
		//{
		//	if( (predictedPos - predictedProj).sqr() < CELL_SIZE*CELL_SIZE && brake_len > 1 )
		//	{
		//		_arrivalPoint = predictedProj + brake;
		//	}
		//	else
		//	{
				_arrivalPoint = desiredProjOffset;
		//	}
		//}

	}


//	GC_Camera::GetWorldMousePos(_arrivalPoint);

	

/*
	while( !_path.empty() )
	{
		float desired = _path.size()>1 ? (_pickupCurrent ?
			_pickupCurrent->GetRadius() : 30.0f) : (float) CELL_SIZE / 2;
		float current = (GetVehicle()->GetPos() - _path.front().coord).len();
		if( current > desired )
		{
			break;
		}
		_path.pop_front();
	}

	if( !_path.empty() )
		destPoint = _path.front().coord;
*/

	pVehState->_bExplicitBody = false;
	pVehState->_bExplicitTower = false;
	pVehState->_bState_TowerCenter = true;



	// проверка убитости основной цели
	if( _target && _target->IsKilled() )
	{
		FreeTarget(); // free killed target
		ClearPath();
	}

	if( !GetVehicle()->GetWeapon() )
	{
		// no targets if no weapon
		FreeTarget();
		_attackList.clear();
	}


	//
	// пробуем атаковать основную цель
	//
	if( digging && _backTime > 0 )
	{
		pVehState->_bState_MoveBack = true;
		return;
	}
	if( _target && IsTargetVisible(GetRawPtr(_target)) &&
		(!digging || (_target->GetPos() - currentPos).sqr() < 9*CELL_SIZE*CELL_SIZE) )
	{
		assert(GetVehicle()->GetWeapon());

		vec2d fake = _target->GetPos();
		GC_Vehicle *enemy = dynamic_cast<GC_Vehicle *>(GetRawPtr(_target));
		if( ws->bNeedOutstrip && _level > 1 && enemy )
		{
			CalcOutstrip(enemy, ws->fProjectileSpeed, fake);
		}

		float len = (_target->GetPos() - GetVehicle()->GetPos()).len();
		TowerTo(pVehState, fake, len > ws->fAttackRadius_crit && len <= ws->fAttackRadius_max, ws);

		vec2d d = _target->GetPos() - currentPos;
		float d_len = d.len();
		float retreat = std::min(ws->fAttackRadius_min, ws->fAttackRadius_max * 0.8f);
		if( enemy && g_level->bridges.round && !g_level->IsFortressMap() )
		{
			auto gun = GetVehicle()->GetWeapon();
			float cells = 0;
			if( dynamic_cast<GC_Weap_Gauss*>(gun) ) cells = 14;
			else if( dynamic_cast<GC_Weap_Cannon*>(gun) ) cells = 11;
			else if( dynamic_cast<GC_Weap_RocketLauncher*>(gun) ) cells = 9;
			else if( dynamic_cast<GC_Weap_AutoCannon*>(gun) ) cells = 7;
			if( cells > 0 )
			{
				retreat = std::min(cells * CELL_SIZE, ws->fAttackRadius_max * 0.7f);
				if( d_len < retreat + CELL_SIZE ) _arrivalPoint = currentPos;
			}
		}
		if( d_len < retreat && !g_level->IsBattleRoyale() )
		{
			if( d_len < 1 )
			{
				d = -currentDir;
				d_len = 1;
			}
			_arrivalPoint = currentPos + d * (1 - retreat / d_len);
		}
	}

	//
	// пробуем атаковать побочную цель
	//
	else if( digging && !_path.empty() )
	{
		// Drive the ram along the tunnel, even if a side brick hides the next wall.
		TowerTo(pVehState, _arrivalPoint, _backTime <= 0, ws);
	}
	else if( !_attackList.empty() )
	{
		assert(GetVehicle()->GetWeapon());
		// A doorway may span several bricks. Shoot the visible one first.
		for( const auto &entry : _attackList )
		{
			auto target = GetRawPtr(entry);
			if( IsTargetVisible(target) )
			{
				const float len = (target->GetPos() - currentPos).len();
				TowerTo(pVehState, target->GetPos(), len > ws->fAttackRadius_crit && len <= ws->fAttackRadius_max, ws);
				break;
			}
			if( !g_level->bridges.round || g_level->IsFortressMap() ) break;
		}
	}


	//
	// avoid obstacles
	//

	if( brake.sqr() > 0 )
	{
		vec2d angle[] = {vec2d(PI/4), vec2d(0), vec2d(-PI/4)};
		float len[] = {1,2,1};

		float min_d = -1;
		vec2d min_hit, min_norm;
		for( int i = 0; i < 3; ++i )
		{
			vec2d tmp = Vec2dAddDirection(GetVehicle()->GetDirection(), vec2d(angle[i]));

			vec2d x0 = GetVehicle()->GetPos() + tmp * GetVehicle()->GetRadius();
			vec2d a  = brake * len[i];

			vec2d hit, norm;
			GC_Object *o = g_level->TraceNearest(
				g_level->grid_rigid_s, 
				GetVehicle(), 
				x0,
				a,
				&hit,
				&norm
			);

			if( o && o == GetRawPtr(_target) && g_level->IsBattleRoyale() &&
				dynamic_cast<GC_Weap_Ram*>(GetVehicle()->GetWeapon()) )
				continue;
			if( digging && o && (o->GetType() == GC_Wall::GetTypeStatic() || o == GetRawPtr(_target)) )
				continue;
			if( o )
			{
				if( 1 == i && (hit - currentPos).len() < GetVehicle()->GetRadius() )
				{
					_backTime = 0.5f;
				}

				float d = (hit - x0).sqr();
				if( min_d < 0 || d < min_d )
				{
					min_d = d;
					min_hit = hit;
					min_norm = norm;
				}
			}
		}

		if( min_d > 0 )
		{
			vec2d hit_dir = currentDir; // (min_hit - currentPos).Normalize();
			vec2d lateral = min_norm - hit_dir * (min_norm * hit_dir);
			if( lateral.sqr() > 0.0001f ) min_norm += lateral.Normalize();
			min_norm.Normalize();
			min_norm *= 1.4142f;// sqrt(2)
			_arrivalPoint = min_hit + min_norm * GetVehicle()->GetRadius();
			g_level->DbgLine(min_hit, _arrivalPoint, 0xff0000ff);
		}
	}

	g_level->DbgLine(GetVehicle()->GetPos(), _arrivalPoint, 0x0000ffff);


	//
	// обычное следование пути
	//

	float dst = (currentPos - _arrivalPoint).sqr();
	if( dst > CELL_SIZE*CELL_SIZE/16 )
	{
		if( _backTime <= 0 )
		{
			RotateTo(pVehState, _arrivalPoint, dst > brakeSqr, false);
		}
		else
		{
			pVehState->_bState_MoveBack = true;
		}
	}


	//if( GetVehicle()->_lv.len() < GetVehicle()->GetMaxSpeed() * 0.1f
	//	/* && engine_working_time > 1 sec */ )
	//{
	//	// застряли :(
	//	SetL1(L1_STICK);
	//	_pickupCurrent = NULL;
	//}
}

bool GC_PlayerAI::IsTargetVisible(GC_RigidBodyStatic *target, GC_RigidBodyStatic** ppObstacle)
{
	assert(GetVehicle()->GetWeapon());

	if( !InBotView(GetVehicle()->GetPos(), target->GetPos()) )
		return false;

	GC_RigidBodyStatic *object = (GC_RigidBodyStatic *) g_level->TraceNearest(
		g_level->grid_rigid_s,
		GetVehicle(),
		GetVehicle()->GetPos(),
		target->GetPos() - GetVehicle()->GetPos() );

	if( object && object != target )
	{
		// может возникнуть ошибка, если цель убита
		if( ppObstacle ) *ppObstacle = object;
		return false;
	}
	else
	{
		if( ppObstacle ) *ppObstacle = NULL;
		return true;
	}
}

void GC_PlayerAI::OnRespawn()
{
	SetFlags(ScoutedRoom | CheckedHealth | CheckedFarHealth | TrailMask, false);
	if( GetTeam() == Level::FortressAttackers && g_level->FindObject("fortress_trails") )
	{
		const float y = GetVehicle()->GetPos().y / CELL_SIZE;
		for( int i = 0; i < _countof(TrailGates); ++i )
			if( fabsf(y - TrailGates[i]) < 2 ) SetFlags(TrailLane * (i+1), true);
	}
	_progressOrigin = _arrivalPoint = GetVehicle()->GetPos();
	_backTime = _stickTime = _escapeTime = _battleExploreUntil = 0;
	SetL1(L1_NONE);
	SetL2(L2_PATH_SELECT);
	_jobManager.RegisterMember(this);
	SelectFavoriteWeapon();
}

void GC_PlayerAI::Kill()
{
	// a killed object is only freed when nothing references it; bots reference each other's
	// tanks (targets, attack list), so without this the demo bots of the intro survived Level::Clear
	// as dead entries of LIST_players and showed up in the network lobby
	_pickupCurrent = NULL;
	_attackList.clear();
	ClearPath();
	FreeTarget();
	GC_Player::Kill(); // kills the vehicle, which unregisters us from the job manager via OnDie
}

void GC_PlayerAI::OnDie()
{
	_pickupCurrent = NULL;
	ClearPath();
	FreeTarget();

	_jobManager.UnregisterMember(this);
}

void GC_PlayerAI::LockTarget(const SafePtr<GC_RigidBodyStatic> &target)
{
	assert(target);
	assert(GetVehicle());
	assert(GetVehicle()->GetWeapon());

	if( target != _target )
	{
		FreeTarget();
		_target = target;
	}
}

void GC_PlayerAI::FreeTarget()
{
	_target = NULL;
}

////////////////////////////////////////////
// debug graphics

void GC_PlayerAI::debug_draw()
{
	if( !_path.empty() )
	{
//		Ellipse(hdc, int(_path.front().coord.x) - 2, int(_path.front().coord.y) - 2,
//					 int(_path.front().coord.x) + 2, int(_path.front().coord.y) + 2);

		std::list<PathNode>::iterator it = _path.begin();
		for(;;)
		{
			vec2d v = it->coord;
			if( ++it == _path.end() ) break;
			g_level->DbgLine(v, it->coord, 0xffffffff);
		}
	}
/*
	if( _target )
	{
		if( GetVehicle() )
		{
			g_render->DrawLine(_target->GetPos(), GetVehicle()->GetPos(), 0xff00ffff);
		}
	}
*/

	/*
	CAttackList al(_AttackList);
	int count = 1;
	while( !al.IsEmpty() )
	{
		GC_RigidBodyStatic *target = al.Pop();
		FRECT frect;
		target->GetGlobalRect(frect);

		RECT rect;
		rect.left = (long) frect.left;
		rect.top = (long) frect.top;
		rect.right = (long) frect.right;
		rect.bottom = (long) frect.bottom;


		Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
		char s[20];
		wsprintf(s, "%d", count);
		DrawText(hdc, s, -1, &rect, DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOCLIP);
		++count;
	}
*/

}

PropertySet* GC_PlayerAI::NewPropertySet()
{
	return new MyPropertySet(this);
}

GC_PlayerAI::MyPropertySet::MyPropertySet(GC_Object *object)
  : BASE(object)
  , _propLevel( ObjectProperty::TYPE_INTEGER, "level" )
  , _propActive( ObjectProperty::TYPE_INTEGER, "active" )
{
	_propLevel.SetIntRange(0, AI_MAX_LEVEL);
	_propActive.SetIntRange(0, 1);
}

int GC_PlayerAI::MyPropertySet::GetCount() const
{
	return BASE::GetCount() + 2;
}

ObjectProperty* GC_PlayerAI::MyPropertySet::GetProperty(int index)
{
	if( index < BASE::GetCount() )
		return BASE::GetProperty(index);

	switch( index - BASE::GetCount() )
	{
	default: assert(false);
	case 0: return &_propLevel;
	case 1: return &_propActive;
	}
}

void GC_PlayerAI::MyPropertySet::MyExchange(bool applyToObject)
{
	BASE::MyExchange(applyToObject);

	GC_PlayerAI *tmp = static_cast<GC_PlayerAI *>(GetObject());

	if( applyToObject )
	{
		tmp->SetLevel( _propLevel.GetIntValue() );
		tmp->SetActive( 0 != _propActive.GetIntValue() );
	}
	else
	{
		_propLevel.SetIntValue(tmp->_level);
		_propActive.SetIntValue(tmp->GetActive());
	}
}


///////////////////////////////////////////////////////////////////////////////
// end of file
