// projectiles.cpp
///////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "projectiles.h"

#include "level.h"
#include "macros.h"
#include "functions.h"

#include "fs/SaveFile.h"

#include "config/Config.h"

#include "GameClasses.h"
#include "crate.h"
#include "Effects.h"
#include "light.h"
#include "sound.h"
#include "particles.h"
#include "Player.h"
#include "RigidBodyDinamic.h"

static constexpr DWORD HasFlightRange = GC_FLAG_PROJECTILE_ << 2;

namespace weapon_range
{
	// These are final ranges in cells, independent of the general 1.5x bonus.
	float Autocannon() { return (g_level->IsBattleRoyale() ? 20.f : bal::autocannon_range) * CELL_SIZE; }
	float Plasma()     { return (g_level->IsBattleRoyale() ? 24.f : bal::plazma_range) * CELL_SIZE; }
	float Bfg()        { return (g_level->IsBattleRoyale() ? 35.f : bal::bfg_range) * CELL_SIZE; }
	float Minigun()    { return (g_level->IsBattleRoyale() ? 16.f : bal::minigun_range) * CELL_SIZE; }
	float Flamer()     { return (g_level->IsBattleRoyale() ? 12.f : bal::zippo_range) * CELL_SIZE; }

	float Ripper()     { return (g_level->IsBattleRoyale() ? 44.f : bal::ripper_range) * CELL_SIZE; }
}

namespace digging
{
// These two classes each have their own flags. Only write the extra state
// for shots already digging, so previous saves still load.
constexpr DWORD HasDigState = GC_FLAG_PROJECTILE_;

bool EnabledFor(GC_RigidBodyStatic *object)
{
	return object->GetType() == GC_Wall::GetTypeStatic() && g_level->DiggingBoostEnabled();
}

// A brick may appear in multiple grid lists. Query by cell centre and
// release the iterators before running a wall's destruction script.
GC_Wall *WallAt(vec2d pos)
{
	if( pos.x < 0 || pos.y < 0 || pos.x >= g_level->_sx || pos.y >= g_level->_sy )
		return nullptr;
	PtrList<ObjectList> lists;
	g_level->grid_walls.OverlapPoint(lists, pos / LOCATION_SIZE);
	for( auto list : lists )
	{
		FOREACH(*list, GC_Wall, wall)
		{
			if( !wall->IsKilled() && (wall->GetPos() - pos).sqr() < 1 )
				return wall;
		}
	}
	return nullptr;
}

GC_Wall *BrickAt(vec2d pos)
{
	auto wall = WallAt(pos);
	return wall && wall->GetType() == GC_Wall::GetTypeStatic() ? wall : nullptr;
}

void Break(GC_RigidBodyStatic *brick, GC_Player *owner, float fraction = 1)
{
	brick->TakeDamage(brick->GetHealthMax() * fraction, brick->GetPos(), owner);
}

const vec2d offsets[] = {{CELL_SIZE, 0}, {-CELL_SIZE, 0}, {0, CELL_SIZE}, {0, -CELL_SIZE}};

void Blast(vec2d centre, GC_Player *owner)
{
	for( int y = -1; y <= 1; ++y )
		for( int x = -1; x <= 1; ++x )
			if( auto brick = BrickAt(centre + vec2d(x * CELL_SIZE, y * CELL_SIZE)) )
				Break(brick, owner);
}

// Follow the shot along the dominant grid axis. For an even width, open
// the second cell on the side closest to the actual point of impact.
vec2d Tunnel(vec2d centre, vec2d hit, vec2d dir, GC_Player *owner, int width, int depth)
{
	const bool horizontal = fabsf(dir.x) >= fabsf(dir.y);
	const vec2d side = horizontal ? vec2d(0, 1) : vec2d(1, 0);
	const float major = horizontal ? fabsf(dir.x) : fabsf(dir.y);
	const vec2d step = dir / major;
	const float bias = (hit - centre) * side;
	int row = 0;
	for( ; row < depth; ++row )
	{
		vec2d along = step * (float)row;
		float lateral = along * side;
		vec2d base = centre + (along - side * lateral) * CELL_SIZE;
		int middle = (int)floorf(lateral + 0.5f);
		vec2d cell = base + side * (middle * CELL_SIZE);
		if( cell.x < 0 || cell.y < 0 || cell.x >= g_level->_sx || cell.y >= g_level->_sy ) break;
		auto wall = WallAt(cell);
		if( wall && wall->GetType() != GC_Wall::GetTypeStatic() ) break;
		int first = width == 3 ? middle - 1 : (int)floorf(lateral + bias / CELL_SIZE);
		for( int i = first; i < first + width; ++i )
			if( auto brick = BrickAt(base + side * (i * CELL_SIZE)) )
				Break(brick, owner);
	}
	return hit + step * (row * CELL_SIZE);
}

void Chain(GC_RigidBodyStatic *first, GC_Player *owner)
{
	// Removing each block as it is discovered prevents revisits. Only
	// connected bricks conduct the chain, even at the edge of a cavity.
	vec2d queue[6] = {first->GetPos()};
	int count = 1;
	Break(first, owner);
	for( int i = 0; i < count; ++i )
		for( auto offset : offsets )
			if( auto brick = BrickAt(queue[i] + offset) )
			{
				queue[count++] = brick->GetPos();
				Break(brick, owner);
				if( count == _countof(queue) ) return;
			}
}

void Ignite(GC_RigidBodyStatic *brick, GC_Player *owner)
{
	if( brick->CheckFlags(GC_FLAG_WALL_BURNING) ) return;
	brick->SetFlags(GC_FLAG_WALL_BURNING, true);
	fx::FireTrail(brick->GetPos(), vec2d(0, -1), 30, 18, 5);
	// A single saved timer per brick. Allow for rounding on the last tick.
	new GC_HealthDaemon(brick, owner, (brick->GetHealthMax() + 0.01f) / 0.4f, 0.4f);
}

// Distance to the entire segment keeps the width independent of frame time.
void ClearSweep(vec2d start, vec2d end, GC_Player *owner)
{
	vec2d delta = end - start;
	float lengthSq = delta.sqr();
	int x0 = (int)floorf(std::min(start.x, end.x) / CELL_SIZE) - 2;
	int y0 = (int)floorf(std::min(start.y, end.y) / CELL_SIZE) - 2;
	int x1 = (int)floorf(std::max(start.x, end.x) / CELL_SIZE) + 2;
	int y1 = (int)floorf(std::max(start.y, end.y) / CELL_SIZE) + 2;
	for( int y = y0; y <= y1; ++y )
		for( int x = x0; x <= x1; ++x )
		{
			vec2d centre((x + 0.5f) * CELL_SIZE, (y + 0.5f) * CELL_SIZE);
			float t = lengthSq > 0 ? (centre - start) * delta / lengthSq : 0;
			vec2d closest = start + delta * std::max(0.0f, std::min(t, 1.0f));
			if( (centre - closest).sqr() > 4 * CELL_SIZE * CELL_SIZE ) continue;
			if( auto brick = BrickAt(centre) ) Break(brick, owner);
		}
}
}

///////////////////////////////////////////////////////////////////////////////

GC_Projectile::GC_Projectile(GC_RigidBodyStatic *ignore, GC_Player *owner, bool advanced, bool trail,
                             const vec2d &pos, const vec2d &v, const char *texture, float range)
  : GC_2dSprite()
  , _memberOf(this)
  , _light(new GC_Light(GC_Light::LIGHT_POINT))
  , _owner(owner)
  , _ignore(ignore)
  , _hitDamage(0)
  , _trailDensity(10.0f)
  , _trailPath(0.0f)
  , _velocity(v.len())
  , _hitImpulse(0)
{
	SetZ(Z_PROJECTILE);
	SetShadow(true);

	SetFlags(GC_FLAG_PROJECTILE_ADVANCED, advanced);
	SetFlags(GC_FLAG_PROJECTILE_TRAIL, trail);

	SetTexture(texture);
	MoveTo(pos, false);

	vec2d dir(v);
	dir.Normalize();
	SetDirection(dir);

	if( range != FLT_MAX )
	{
		// Intersect the muzzle ray with the range circle around the firing tank.
		const vec2d offset = ignore ? pos - ignore->GetPos() : vec2d(0, 0);
		const float forward = offset * dir;
		const float radius = std::max(0.0f, range);
		_remaining = radius > offset.len()
			? sqrtf(std::max(0.0f, radius * radius - offset.sqr() + forward * forward)) - forward : 0;
		SetFlags(HasFlightRange, true);
	}

	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FIXED);
}

GC_Projectile::GC_Projectile(FromFile)
  : GC_2dSprite(FromFile())
  , _memberOf(this)
{
}

GC_Projectile::~GC_Projectile()
{
}

void GC_Projectile::Kill()
{
	_owner  = NULL;
	_ignore = NULL;
	if( _light )
	{
		if( _light->GetTimeout() > 0 )
			_light = NULL;
		else
			SAFE_KILL(_light);
	}
	GC_2dSprite::Kill();
}

void GC_Projectile::Serialize(SaveFile &f)
{
	GC_2dSprite::Serialize(f);

	f.Serialize(_hitDamage);
	f.Serialize(_hitImpulse);
	f.Serialize(_trailDensity);
	f.Serialize(_trailPath);
	f.Serialize(_velocity);
	f.Serialize(_owner);
	f.Serialize(_ignore);
	if( CheckFlags(HasFlightRange) ) f.Serialize(_remaining);
}

void GC_Projectile::LimitRange(float distance)
{
	_remaining = std::min(_remaining, distance);
	SetFlags(HasFlightRange, true);
}

void GC_Projectile::RestoreEffects()
{
	_light = WrapRawPtr(new GC_Light(GC_Light::LIGHT_POINT));
	SetupLight();
	_light->MoveTo(GetPos());
}

void GC_Projectile::MoveTo(const vec2d &pos, bool trail)
{
	if( trail )
	{
		vec2d e = pos - GetPos();
		float len = e.len();

		e /= len;

		while( _trailPath < len )
		{
			SpawnTrailParticle(GetPos() + e * _trailPath);
			_trailPath += _trailDensity;
		}

		_trailPath -= len;
	}
	else
	{
		_trailPath = g_level->net_frand(_trailDensity);
	}

	_light->MoveTo(pos);
	GC_2dSprite::MoveTo(pos);
}

float GC_Projectile::FilterDamage(float damage, GC_RigidBodyStatic *object)
{
	return damage;
}

void GC_Projectile::ApplyHitDamage(GC_RigidBodyStatic *target, const vec2d &hitPoint)
{
	assert(!target->IsKilled());
	if( GC_RigidBodyDynamic *dyn = dynamic_cast<GC_RigidBodyDynamic *>(target) )
	{
		dyn->ApplyImpulse(GetDirection() * (_hitImpulse * bal::hit_impulse), hitPoint);
	}
	float damage = FilterDamage(_hitDamage, target);
	if( damage >= 0 )
	{
		target->TakeDamage(damage, hitPoint, GetRawPtr(_owner));
	}
	else
	{
		// heal
		target->SetHealthCur(std::min(target->GetHealth() - damage, target->GetHealthMax()));
	}
}

void GC_Projectile::TimeStepFixed(float dt)
{
	GC_2dSprite::TimeStepFixed(dt);

	if( _remaining <= 0 ) { Kill(); return; }
	// Clip before collision detection, including fast rays crossing many cells per tick.
	const float step = std::min(_remaining, _velocity * dt);
	vec2d dx = GetDirection() * step;
	std::vector<Level::CollisionPoint> obstacles;
	g_level->TraceAll(g_level->grid_rigid_s, GetPos(), dx, obstacles);

	if( !obstacles.empty() )
	{
		struct cmp 
		{
			bool operator () (const Level::CollisionPoint &left, const Level::CollisionPoint &right)
			{
				return left.enter < right.enter;
			}
		};
		std::sort(obstacles.begin(), obstacles.end(), cmp());
		for( std::vector<Level::CollisionPoint>::const_iterator it = obstacles.begin(); obstacles.end() != it; ++it )
		{
			if( it->obj->IsKilled() || _ignore == it->obj )
			{
				continue;
			}
			_ignore = NULL;

			vec2d enter = GetPos() + dx * (it->enter + 0.5f);
			float depth = it->exit - it->enter;
			float relativeDepth = depth > std::numeric_limits<float>::epsilon() ?
				(std::min(.5f, it->exit) - std::max(-.5f, it->enter)) / depth : 1;
			assert(!_isnan(relativeDepth) && _finite(relativeDepth));
			assert(relativeDepth >= 0);

			AddRef();
			const vec2d start = GetPos();
			bool stop = OnHit(GetRawPtr(it->obj), enter, it->normal, relativeDepth);
			if( stop )
			{
				if( !IsKilled() )
				{
					_ignore = NULL;
					// A bounce consumes only the path to the collision.
					_remaining -= (GetPos() - start).len();
					if( _remaining <= 0 ) Kill();
				}
				Release();
				return;
			}
			Release();
		}
	}

	_remaining -= step;
	MoveTo(GetPos() + dx, CheckFlags(GC_FLAG_PROJECTILE_TRAIL));
	if( _remaining <= 0 || GetPos().x < 0 || GetPos().x > g_level->_sx ||
		GetPos().y < 0 || GetPos().y > g_level->_sy )
	{
		Kill();
	}
}

void GC_Projectile::SetTrailDensity(float density)
{
	_trailDensity = density;
	_trailPath = g_level->net_frand(density);
}

void GC_Projectile::SetHitDamage(float damage)
{
	_hitDamage = damage;
}

void GC_Projectile::SetHitImpulse(float impulse)
{
	_hitImpulse = impulse;
}

// inline
GC_RigidBodyStatic* GC_Projectile::GetIgnore() const
{
	return _ignore && !_ignore->IsKilled() ? GetRawPtr(_ignore) : NULL;
}


///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Rocket)
{
	return true;
}

GC_Rocket::GC_Rocket(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_rocket", g_level->WeaponRange(bal::rockets_range))
  , _timeHomming(0.0f)
{
	SetTrailDensity(1.5f);
	SetHitImpulse(15);

	new GC_Sound_link(SND_RocketFly, SMODE_LOOP, this);

	// advanced rocket searches for target
	if( GetAdvanced() )
	{
		GC_RigidBodyDynamic *pNearestTarget = NULL; // by angle
		float nearest_cosinus = 0;

		FOREACH( g_level->GetList(LIST_vehicles), GC_RigidBodyDynamic, veh )
		{
			if( veh->IsKilled() || GetOwner() == veh->GetOwner() )
				continue;

			if( veh != g_level->TraceNearest(g_level->grid_rigid_s, GetIgnore(), GetPos(), veh->GetPos() - GetPos()) )
			{
				// target invisible
				continue;
			}

			vec2d target;
			if( !g_level->CalcOutstrip(GetPos(), _velocity, veh->GetPos(), veh->_lv, target) )
			{
				// target is moving too fast
				continue;
			}

			vec2d a = target - GetPos();

			// косинус угла направления на цель
			float cosinus = (a * GetDirection()) / a.len();

			if( cosinus > nearest_cosinus )
			{
				nearest_cosinus = cosinus;
				pNearestTarget = veh;
			}
		}

		// выбираем только если ближе 20 градусов
		if( nearest_cosinus > 0.94f )
		{
			_target = WrapRawPtr(pNearestTarget);
		}
	}

	fx::Sound(SND_RocketShoot, GetPos());
}

GC_Rocket::GC_Rocket(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_Rocket::~GC_Rocket()
{
}

void GC_Rocket::Kill()
{
	FreeTarget();
	GC_Projectile::Kill();
}

void GC_Rocket::Serialize(SaveFile &f)
{
	GC_Projectile::Serialize(f);
	f.Serialize(_timeHomming);
	f.Serialize(_target);
}

bool GC_Rocket::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	(new GC_Boom_Standard(hit + norm, GetOwner()))->_damage = DAMAGE_ROCKET_AK47;
	if( digging::EnabledFor(object) )
		digging::Blast(object->GetPos(), GetOwner());
	else
		ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_Rocket::SpawnTrailParticle(const vec2d &pos)
{
	fx::RocketTrail(pos, GetDirection(), _velocity, !!_target);
}

void GC_Rocket::TimeStepFixed(float dt)
{
	_timeHomming += dt;

	if( _target )
	{
		if( _target->IsKilled() || WEAP_RL_HOMMING_TIME < _timeHomming )
		{
			FreeTarget();
		}
		else
		{
			vec2d target;
			g_level->CalcOutstrip(GetPos(), _velocity, _target->GetPos(), _target->_lv, target);

			vec2d a = target - GetPos();

			vec2d p = a - GetDirection();
			vec2d dv = p - GetDirection() * (GetDirection() * p);

			float ldv = dv.len();
			if( ldv > 0 )
			{
				dv /= (ldv * _velocity);
				dv *= WEAP_RL_HOMMING_FACTOR;

				vec2d dir(GetDirection());
				dir += dv * dt;
				dir.Normalize();
				SetDirection(dir);
			}
		}
	}

	GC_Projectile::TimeStepFixed(dt);
}

void GC_Rocket::FreeTarget()
{
	_target = NULL;
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Bullet)
{
	return true;
}

GC_Bullet::GC_Bullet(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, true, x, v, "projectile_bullet", ignore ? weapon_range::Minigun() : FLT_MAX)
  , _trailEnable(false)
{
	SetHitDamage(advanced ? DAMAGE_BULLET * 2 : DAMAGE_BULLET);
	SetHitImpulse(5);
	SetTrailDensity(5.0f);

	SetupLight();
}

void GC_Bullet::Draw() const
{
	fx::RoundTracer(GetPosPredicted(), GetDirection(), 11, 2);
}

void GC_Bullet::SetupLight()
{
	_light->SetActive(_trailEnable);
}

GC_Bullet::GC_Bullet(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_Bullet::~GC_Bullet()
{
}

void GC_Bullet::Serialize(SaveFile &f)
{
	GC_Projectile::Serialize(f);
	f.Serialize(_trailEnable);
}

bool GC_Bullet::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	fx::BulletHit(hit, norm);
	if( CheckFlags(GC_FLAG_BULLET_MINIGUN) && digging::EnabledFor(object) )
		digging::Break(object, GetOwner(), GetAdvanced() ? 0.67f : 0.334f);
	else
		ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_Bullet::SpawnTrailParticle(const vec2d &pos)
{
	// a tracer now and then; only the look, so the random numbers are not the game's
	if( !(rand() & (_trailEnable ? 0x1f : 0x7F)) )
	{
		_trailEnable = !_trailEnable;
		_light->SetActive(_trailEnable);
	}

	if( _trailEnable )
		fx::BulletTrail(pos, GetDirection());
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_TankBullet)
{
	return true;
}

GC_TankBullet::GC_TankBullet(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_cannon", g_level->WeaponRange(bal::cannon_range))
{
	SetTrailDensity(5.0f);
	SetHitDamage(DAMAGE_TANKBULLET);
	SetHitImpulse(100);
	SetupLight();
	fx::Sound(SND_Shoot, GetPos());
}

void GC_TankBullet::Draw() const
{
	fx::RoundTracer(GetPosPredicted(), GetDirection(), 22, 4);
	GC_2dSprite::Draw();
}

void GC_TankBullet::SetupLight()
{
	_light->SetActive(GetAdvanced());
}

GC_TankBullet::GC_TankBullet(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_TankBullet::~GC_TankBullet()
{
}

bool GC_TankBullet::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	if( GetAdvanced() )
	{
		(new GC_Boom_Big( vec2d(__max(0, __min(g_level->_sx - 1, hit.x + norm.x)),
								__max(0, __min(g_level->_sy - 1, hit.y + norm.y))),
						  GetOwner() ))->_time_boom = 0.05f;
	}
	else
	{
		fx::CannonHit(hit, norm);
	}

	if( digging::EnabledFor(object) )
		digging::Tunnel(object->GetPos(), hit, GetDirection(), GetOwner(), 3, 4);
	else
		ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_TankBullet::SpawnTrailParticle(const vec2d &pos)
{
	fx::CannonTrail(pos, GetDirection(), GetAdvanced());
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_PlazmaClod)
{
	return true;
}

GC_PlazmaClod::GC_PlazmaClod(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_plazma", weapon_range::Plasma())
{
	SetHitDamage(DAMAGE_PLAZMA);
	SetTrailDensity(4.0f);

	fx::Sound(SND_PlazmaFire, GetPos());
}

GC_PlazmaClod::GC_PlazmaClod(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_PlazmaClod::~GC_PlazmaClod()
{
}

bool GC_PlazmaClod::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	if( digging::EnabledFor(object) )
	{
		fx::PlazmaHit(hit, norm);
		digging::Chain(object, GetOwner());
		Kill();
		return true;
	}
	if( GetAdvanced() && !object->IsKilled() )
	{
		new GC_HealthDaemon(object, GetOwner(), 15.0f, 2.0f);
	}

	fx::PlazmaHit(hit, norm);
	ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_PlazmaClod::SpawnTrailParticle(const vec2d &pos)
{
	fx::PlazmaTrail(pos);
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_BfgCore)
{
	return true;
}

GC_BfgCore::GC_BfgCore(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_bfg", weapon_range::Bfg())
  , _time(0)
{
	fx::Sound(SND_BfgFire, GetPos());

	SetTrailDensity(2.5f);
	SetHitDamage(DAMAGE_BFGCORE * (g_level->IsBattleRoyale() ? 1.15f : 1.f));

	FindTarget();

	SetupLight();
}

void GC_BfgCore::SetupLight()
{
	_light->SetRadius(WEAP_BFG_RADIUS * 2);
}

GC_BfgCore::GC_BfgCore(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_BfgCore::~GC_BfgCore()
{
}

void GC_BfgCore::FindTarget()
{
	GC_RigidBodyDynamic *pNearestTarget = NULL; // by angle
	float nearest_cosinus = 0;

	FOREACH( g_level->GetList(LIST_vehicles), GC_RigidBodyDynamic, veh )
	{
		if( veh->IsKilled() || GetOwner() == veh->GetOwner() ) continue;

		// проверка видимости цели
		if( veh != g_level->TraceNearest(g_level->grid_rigid_s,
			GetIgnore(), GetPos(), veh->GetPos() - GetPos()) ) continue;

		vec2d a = veh->GetPos() - GetPos();

		// косинус угла направления на цель
		float cosinus = (a * GetDirection()) / a.len();

		if( cosinus > nearest_cosinus )
		{
			nearest_cosinus = cosinus;
			pNearestTarget = veh;
		}
	}

	// выбираем только если ближе 30 градусов
	if( nearest_cosinus > 0.87f )
		_target = pNearestTarget;
}

void GC_BfgCore::Kill()
{
	_target = NULL;
	GC_Projectile::Kill();
}

void GC_BfgCore::Serialize(SaveFile &f)
{
	GC_Projectile::Serialize(f);
	f.Serialize(_time);
	f.Serialize(_target);
	if( CheckFlags(digging::HasDigState) ) f.Serialize(_digRemaining);
}

bool GC_BfgCore::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	if (g_level->IsBattleRoyale())
	{
		// After piercing the first obstacle the generic projectile no longer
		// ignores its launcher. A returning orb must still spare its owner.
		if (GetOwner() && object->GetOwner() == GetOwner()) return false;
		if (object->GetType() == GC_Wall::GetTypeStatic() || object->GetType() == GC_Crate::GetTypeStatic())
		{
			// Use normal destruction so caches, debris and the driving grid update.
			if (object->TakeDamage(object->GetHealthMax(), hit, GetOwner())) return false;
		}
	}
	if( digging::EnabledFor(object) )
	{
		if( !CheckFlags(digging::HasDigState) )
		{
			SetFlags(digging::HasDigState, true);
			_digRemaining = 8 * CELL_SIZE + std::max(0.0f, (hit - GetPos()) * GetDirection());
		}
		digging::Break(object, GetOwner());
		return false;
	}
	fx::BfgHit(hit, norm);
	ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_BfgCore::SpawnTrailParticle(const vec2d &pos)
{
	fx::BfgTrail(pos);
}

void GC_BfgCore::TimeStepFixed(float dt)
{
	const bool royale = g_level->IsBattleRoyale();
	const float fieldDamage = royale ? GetHitDamage() : DAMAGE_BFGCORE;
	_time += dt;
	if( _time * ANIMATION_FPS >= 1 )
	{
		SetFrame( (GetCurrentFrame() + 1)  % GetFrameCount() );
		_time -= 1/ANIMATION_FPS;
		FindTarget();
	}

	FOREACH( g_level->GetList(LIST_vehicles), GC_RigidBodyDynamic, veh )
	{
		if( !veh->IsKilled() )
		{
			const float R = WEAP_BFG_RADIUS;
			float damage = (1 - (GetPos() - veh->GetPos()).len() / R) *
				(fabs(veh->_lv.len()) / SPEED_BFGCORE * 10 + 0.5f);

			if( damage > 0 && !((royale || GetAdvanced()) && GetOwner() == veh->GetOwner()) )
			{
				vec2d delta(GetPos() - veh->GetPos());
				delta.Normalize();
				vec2d d = delta + g_level->net_vrand(1.0f);
				veh->TakeDamage(damage * fieldDamage * dt, veh->GetPos() + d, GetOwner());
			}
		}
	}

	//------------------------------------------

	if( _target )
	{
		if( _target->IsKilled() )
		{
			_target = NULL;
		}
		else
		{
			vec2d target;
			g_level->CalcOutstrip(GetPos(), _velocity, _target->GetPos(), _target->_lv, target);

			vec2d a = target - GetPos();

			vec2d p = a - GetDirection();
			vec2d dv = p - GetDirection() * (GetDirection() * p);

			float ldv = dv.len();
			if( ldv > 0 )
			{
				dv /= (ldv * _velocity);
				dv *= (3.0f * fabs(_target->_lv.len()) / WEAP_BFG_TARGET_SPEED + GetAdvanced() ? 1 : 0) * WEAP_BFG_HOMMING_FACTOR;

				vec2d dir(GetDirection());
				dir += dv * dt;
				dir.Normalize();
				SetDirection(dir);
			}
		}
	}

	if( !g_level->DiggingBoostEnabled() )
	{
		GC_Projectile::TimeStepFixed(dt);
		return;
	}

	// Process the area only after consuming the collision list. Concrete
	// and other normal contacts still stop the orb.
	SafePtr<GC_BfgCore> keepAlive(this);
	const vec2d start = GetPos();
	if( _digRemaining > 0 && _velocity > 0 )
		dt = std::min(dt, _digRemaining / _velocity);
	GC_Projectile::TimeStepFixed(dt);
	if( IsKilled() || _digRemaining <= 0 ) return;
	const float beforeHit = std::max(0.0f, _digRemaining - 8 * CELL_SIZE);
	digging::ClearSweep(start + GetDirection() * beforeHit, GetPos(), GetOwner());
	_digRemaining -= (GetPos() - start).len();
	if( _digRemaining < 0.001f )
	{
		fx::BfgHit(GetPos(), -GetDirection());
		Kill();
	}
}


/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_FireSpark)
{
	return true;
}

static float FlamerDamageScale()
{
	return g_level->IsBattleRoyale() ? 2.4f : 1.f;
}

GC_FireSpark::GC_FireSpark(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_fire", weapon_range::Flamer())
  , _time(0)
  , _timeLife(1)
  , _rotation(frand(10) - 5)
{
	SetHitDamage(DAMAGE_FIRE_HIT * FlamerDamageScale());
	SetTrailDensity(4.5f);
	SetFrame(rand() % GetFrameCount());
	SetupLight();
}

void GC_FireSpark::SetupLight()
{
	_light->SetRadius(0); // grows with the spark every step
	_light->SetIntensity(0.5f);
}

GC_FireSpark::GC_FireSpark(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_FireSpark::~GC_FireSpark()
{
}

void GC_FireSpark::Serialize(SaveFile &f)
{
	GC_Projectile::Serialize(f);
	f.Serialize(_time);
	f.Serialize(_timeLife);
	f.Serialize(_rotation);
}

void GC_FireSpark::Draw() const
{
	vec2d pos = GetPosPredicted();
	float r = GetRadius();
	g_texman->DrawSprite(GetTexture(), GetCurrentFrame(), GetColor(), pos.x, pos.y, r, r, GetDirection());
}

bool GC_FireSpark::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	assert(!object->IsKilled());
	if( CheckFlags(GC_FLAG_FIRESPARK_SETFIRE) && digging::EnabledFor(object) )
	{
		// Limit the spread to one ring so a single spark cannot clear the map.
		digging::Ignite(object, GetOwner());
		for( auto offset : digging::offsets )
			if( auto brick = digging::BrickAt(object->GetPos() + offset) )
				digging::Ignite(brick, GetOwner());
		Kill();
		return true;
	}

	vec2d nn(norm.y, -norm.x);

	if( GetDirection() * nn < (g_level->net_frand(0.6f) - 0.3f) )
	{
		nn = -nn;
		_rotation = frand(4) + 5;
	}
	else
	{
		_rotation = -frand(4) - 5;
	}


	float vdotn = GetDirection() * norm;
	float up = (0.5f - 0.6f * g_level->net_frand(vdotn));
	up *= up;
	up *= up;
	up *= up;
	up *= up;

	nn += norm * up;
	nn.Normalize();

	SetDirection(nn);
	_velocity *= 0.9f / (1 + up * 4);

	if( GetAdvanced() && GetOwner() != object->GetOwner()
		&& (g_level->net_rand()&1) && CheckFlags(GC_FLAG_FIRESPARK_SETFIRE) )
	{
		new GC_HealthDaemon(object, GetOwner(), 10.0f * FlamerDamageScale(), 3.0f);
	}

	ApplyHitDamage(object, hit);

	if( GC_RigidBodyStatic *tmp = g_level->TraceNearest(g_level->grid_rigid_s, object, hit, norm) )
	{
		if( tmp->GetOwner() != GetOwner() )
		{
			ApplyHitDamage(tmp, hit);
			Kill();
		}
	}
	else
	{
		MoveTo(hit + norm, true);
	}
	return true;
}

void GC_FireSpark::SpawnTrailParticle(const vec2d &pos)
{
	fx::FireTrail(pos, GetDirection(), _velocity, GetRadius(), _rotation);

	// random walk
	vec2d tmp = GetDirection() + vec2d(GetDirection().y, -GetDirection().x) * (g_level->net_frand(0.06f) - 0.03f);
	SetDirection(tmp.Normalize());
}

float GC_FireSpark::FilterDamage(float damage, GC_RigidBodyStatic *object)
{
	assert(!object->IsKilled());
	if( GetAdvanced() && GetOwner() != object->GetOwner() )
	{
		return CheckFlags(GC_FLAG_FIRESPARK_HEALOWNER) ? -damage / FlamerDamageScale() : 0;
	}
	return damage;
}

void GC_FireSpark::TimeStepFixed(float dt)
{
	float R = GetRadius();
	_light->SetRadius(3*R);

	R *= 1.5; // for damage calculation

	PtrList<ObjectList> receive;
	g_level->grid_rigid_s.OverlapPoint(receive, GetPos() / LOCATION_SIZE);

	const bool healOwner = CheckFlags(GC_FLAG_FIRESPARK_HEALOWNER);

	PtrList<ObjectList>::iterator it1 = receive.begin();
	for( ; it1 != receive.end(); ++it1 )
	{
		FOREACH_SAFE(**it1, GC_RigidBodyStatic, object)
		{
			if( object->CheckFlags(GC_FLAG_RBSTATIC_PHANTOM|GC_FLAG_OBJECT_KILLED) )
			{
				continue;
			}

			vec2d dist = GetPos() - object->GetPos();
			float destLen = dist.len();

			float damage = (1 - destLen / R) * DAMAGE_FIRE * dt;
			if( damage > 0 )
			{
				if( GetAdvanced() && GetOwner() == object->GetOwner() )
				{
					if( healOwner )
					{
						object->SetHealthCur(__min(object->GetHealth() + damage, object->GetHealthMax()));
					}
				}
				else
				{
					vec2d d = dist.Normalize() + g_level->net_vrand(1.0f);
					object->TakeDamage(damage * FlamerDamageScale(), object->GetPos() + d, GetOwner());
				}
			}
		}
	}

	_time += dt;
	if( _time > _timeLife )
	{
		Kill();
	}
	else
	{
		SafePtr<GC_FireSpark> refHolder(this); // the step below may kill the spark and free it

		// this moves the particle by velocity*dt
		GC_Projectile::TimeStepFixed(dt);

		// correct particle's position as if it was affected by air friction
		if( !IsKilled() )
		{
			const float a = 1.5;
			float e = exp(-a * dt);
			vec2d correcton = GetDirection() * (_velocity * ((1 - e) / a - dt));
			_velocity *= e;
			MoveTo(GetPos() + correcton, false);
		}
	}
}

void GC_FireSpark::SetLifeTime(float t)
{
	_timeLife = t;
}

void GC_FireSpark::SetHealOwner(bool heal)
{
	SetFlags(GC_FLAG_FIRESPARK_HEALOWNER, heal);
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_ACBullet)
{
	return true;
}

GC_ACBullet::GC_ACBullet(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, TRUE, x, v, "projectile_ac", weapon_range::Autocannon())
{
	SetHitDamage(DAMAGE_ACBULLET * (g_level->IsBattleRoyale() ? 1.05f : 1.0f));
	SetHitImpulse(20);
	SetTrailDensity(5.0f);
	SetupLight();
}

void GC_ACBullet::Draw() const
{
	fx::RoundTracer(GetPosPredicted(), GetDirection(), 16, 3);
	GC_2dSprite::Draw();
}

void GC_ACBullet::SetupLight()
{
	_light->SetRadius(30);
	_light->SetIntensity(0.6f);
	_light->SetActive(GetAdvanced());
}

GC_ACBullet::GC_ACBullet(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_ACBullet::~GC_ACBullet()
{
}

bool GC_ACBullet::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	fx::AutocannonHit(hit, norm, NULL != dynamic_cast<GC_Wall_Concrete *>(object));
	if( digging::EnabledFor(object) )
	{
		const vec2d centre = object->GetPos();
		digging::Break(object, GetOwner());
		for( auto offset : digging::offsets )
			if( auto brick = digging::BrickAt(centre + offset) )
				digging::Break(brick, GetOwner(), 0.5f);
	}
	else
		ApplyHitDamage(object, hit);
	Kill();
	return true;
}

void GC_ACBullet::SpawnTrailParticle(const vec2d &pos)
{
	fx::AutocannonTrail(pos, GetDirection());
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_GaussRay)
{
	return true;
}

GC_GaussRay::GC_GaussRay(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, true, x, v, NULL)
{
	SetHitDamage(DAMAGE_GAUSS);
	SetHitImpulse(100);
	SetTrailDensity(16.0f);

	fx::Sound(SND_Bolt, GetPos());

	SetupLight();

	SetShadow(false);
	SetZ(Z_NONE);
}

void GC_GaussRay::SetupLight()
{
	// a line along the ray; after a load it starts again from where the ray is
	SAFE_KILL(_light);
	_light = WrapRawPtr(new GC_Light(GC_Light::LIGHT_DIRECT));
	_light->SetRadius(64);
	_light->SetLength(0);
	_light->SetIntensity(1.5f);
	_light->SetLightDirection(-GetDirection());
	_light->MoveTo(GetPos());
}

GC_GaussRay::GC_GaussRay(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_GaussRay::~GC_GaussRay()
{
}

void GC_GaussRay::MoveTo(const vec2d &pos, bool trail)
{
	// OnHit calls this with the exact stop point when the ray runs out of energy.
	// Record only travelled segments, never a projection through the next wall.
	if (trail && GetOwner() && g_level->IsBattleRoyale() && (pos-GetPos()).sqr() > 0.0001f)
		GetOwner()->gaussTrace.push_back({GetPos(), pos, g_level->_time, GetAdvanced()});
	GC_Projectile::MoveTo(pos, trail);
}

void GC_GaussRay::SpawnTrailParticle(const vec2d &pos)
{
	fx::GaussTrail(pos, GetDirection(), GetAdvanced());
	_light->SetLength(_light->GetLength() + GetTrailDensity());
}

bool GC_GaussRay::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	fx::GaussHit(hit, norm);
	// On Four Bridges, concrete keeps the island crossings out of direct fire.
	if( g_level->bridges.round && object->GetType() == GC_Wall_Concrete::GetTypeStatic() )
	{
		MoveTo(hit, CheckFlags(GC_FLAG_PROJECTILE_TRAIL));
		Kill();
		return true;
	}
	if( digging::EnabledFor(object) )
	{
		vec2d end = digging::Tunnel(object->GetPos(), hit, GetDirection(), GetOwner(), 2, 12);
		MoveTo(end, true);
		Kill();
		return true;
	}

	//ApplyHitDamage(object, hit);
	if( GC_RigidBodyDynamic *dyn = dynamic_cast<GC_RigidBodyDynamic *>(object) )
	{
		dyn->ApplyImpulse(GetDirection() * GetHitDamage() / DAMAGE_GAUSS * 100 * bal::hit_impulse, hit);
	}
	float damage = FilterDamage(GetHitDamage(), object);
	if( damage >= 0 )
	{
		object->TakeDamage(damage * relativeDepth, hit, GetOwner());
	}


	if( GetAdvanced() )
		relativeDepth /= 4;
	SetHitDamage(GetHitDamage() - relativeDepth * DAMAGE_GAUSS_FADE);
	SetHitImpulse(GetHitDamage() / DAMAGE_GAUSS * 100);
	if( GetHitDamage() <= 0 )
	{
		MoveTo(hit, CheckFlags(GC_FLAG_PROJECTILE_TRAIL)); // workaround to see trail at last step
		Kill();
		return true;
	}
	return false; // don't stop
}

void GC_GaussRay::Kill()
{
	if( _light && !_light->IsKilled() ) // _light can be killed during level cleanup
		_light->SetTimeout(0.4f);
	GC_Projectile::Kill();
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Disk)
{
	return true;
}

GC_Disk::GC_Disk(const vec2d &x, const vec2d &v, GC_RigidBodyStatic *ignore, GC_Player* owner, bool advanced)
  : GC_Projectile(ignore, owner, advanced, true, x, v, "projectile_disk", weapon_range::Ripper())
{
	SetHitDamage(g_level->net_frand(DAMAGE_DISK_MAX - DAMAGE_DISK_MIN) + DAMAGE_DISK_MIN * (advanced ? 2.0f : 1.0f));
	SetHitImpulse(GetHitDamage() / DAMAGE_DISK_MAX * 20);
	SetTrailDensity(5.0f);
	SetupLight();
}

void GC_Disk::SetupLight()
{
	_light->SetActive(false);
}

GC_Disk::GC_Disk(FromFile)
  : GC_Projectile(FromFile())
{
}

GC_Disk::~GC_Disk()
{
}

void GC_Disk::Serialize(SaveFile &f)
{
	GC_Projectile::Serialize(f);
	if( CheckFlags(digging::HasDigState) ) f.Serialize(_bricksCut);
}

// Scale damage dealt, leaving the disk's bounce budget and impulse intact.
static float RipperDamageScale()
{
	return g_level->IsBattleRoyale() ? 1.1f : 1.f;
}

bool GC_Disk::OnHit(GC_RigidBodyStatic *object, const vec2d &hit, const vec2d &norm, float relativeDepth)
{
	if( digging::EnabledFor(object) )
	{
		SetFlags(digging::HasDigState, true);
		digging::Break(object, GetOwner());
		fx::DiskSparks(hit, norm);
		if( ++_bricksCut < 10 ) return false;
		fx::DiskBurst(hit);
		Kill();
		return true;
	}
	ApplyHitDamage(object, hit);

	SetDirection(GetDirection() - norm * 2 * (GetDirection() * norm));
	const float left = _remaining - (hit + norm - GetPos()).len();
	MoveTo(hit + norm, true);

	fx::DiskSparks(hit, norm);

	SetHitDamage(GetHitDamage() - DAMAGE_DISK_FADE);
	SetHitImpulse(GetHitDamage() / DAMAGE_DISK_MAX * 20);

	auto fragment = [&](float a1, float a2) {
		auto *bullet = new GC_Bullet(GetPos(),
			vec2d(a1 + g_level->net_frand(a2 - a1)) * (g_level->net_frand(2000.0f) + 3000.0f),
			GetIgnore(), GetOwner(), GetAdvanced());
		bullet->SetHitDamage(bullet->GetHitDamage() * RipperDamageScale());
		bullet->LimitRange(left);
	};
	if( GetHitDamage() <= 0 )
	{
		float a = norm.Angle();

		float a1 = a - PI / 3;
		float a2 = a + PI / 3;

		for( int n = 0; n < 14; ++n )
		{
			fragment(a1, a2);
		}

		fx::DiskBurst(hit);
		Kill();
		return true;
	}

	fx::Sound(SND_DiskHit, hit);
	if( GetAdvanced() )
	{
		float a = norm.Angle();

		float a1 = a - PI / 4;
		float a2 = a + PI / 4;

		for( int n = 0; n < 11; ++n )
		{
			fragment(a1, a2);
		}
	}

	fx::DiskBounce(hit, norm);
	return true;
}

void GC_Disk::Draw() const
{
	fx::DrawDisk(GetPosPredicted());
}

void GC_Disk::SpawnTrailParticle(const vec2d &pos)
{
	fx::DiskTrail(pos, GetDirection());
}

float GC_Disk::FilterDamage(float damage, GC_RigidBodyStatic *object)
{
	assert(!object->IsKilled());
	damage *= RipperDamageScale();
	if( GetAdvanced() && GetOwner() == object->GetOwner() )
	{
		return damage / 3; // one third of damage to owner
	}
	return damage;
}

///////////////////////////////////////////////////////////////////////////////
// end of file
