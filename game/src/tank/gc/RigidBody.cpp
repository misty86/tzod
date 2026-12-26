// RigidBody.cpp

#include "stdafx.h"

#include "RigidBody.h"
#include "Macros.h"

#include "level.h"
#include "functions.h"
#include "script.h"

#include "fs/MapFile.h"
#include "fs/SaveFile.h"
#include "config/Config.h"

#include "Sound.h"
#include "Particles.h"
#include "Effects.h"
#include "Vehicle.h"
#include "crate.h"

///////////////////////////////////////////////////////////////////////////////

GC_RigidBodyStatic::GC_RigidBodyStatic()
  : GC_2dSprite()
  , _health(1)
  , _health_max(1)
  , _radius(0)
  , _width(0)
  , _length(0)
{
	AddContext(&g_level->grid_rigid_s);
}

GC_RigidBodyStatic::GC_RigidBodyStatic(FromFile)
  : GC_2dSprite(FromFile())
  , _radius(0) // for proper handling of bad save files
{
}

bool GC_RigidBodyStatic::CollideWithLine(const vec2d &lineCenter, const vec2d &lineDirection,
                                         vec2d &outEnterNormal, float &outEnter, float &outExit)
{
	assert(!_isnan(lineCenter.x) && _finite(lineCenter.x));
	assert(!_isnan(lineCenter.y) && _finite(lineCenter.y));
	assert(!_isnan(lineDirection.x) && _finite(lineDirection.x));
	assert(!_isnan(lineDirection.y) && _finite(lineDirection.y));

	float lineProjL = Vec2dDot(lineDirection, GetDirection());
	float lineProjW = Vec2dCross(lineDirection, GetDirection());
	float lineProjL_abs = fabs(lineProjL);
	float lineProjW_abs = fabs(lineProjW);

	//
	// project box to lineDirection axis
	//

	vec2d delta = GetPos() - lineCenter;
	float halfProjLine = lineProjL_abs * GetHalfWidth() + lineProjW_abs * GetHalfLength();
	if( fabs(Vec2dCross(delta, lineDirection)) > halfProjLine )
		return false;

	//
	// project lineDirection to box axes
	//

	float deltaDotDir = Vec2dDot(delta, GetDirection());
	if( fabs(deltaDotDir) > lineProjL_abs / 2 + GetHalfLength() )
		return false;

	float deltaCrossDir = Vec2dCross(delta, GetDirection());
	if( fabs(deltaCrossDir) > lineProjW_abs / 2 + GetHalfWidth() )
		return false;

	//
	// calc intersection point and normal
	//

	float signW = lineProjW > 0 ? 1.0f : -1.0f;
	float signL = lineProjL > 0 ? 1.0f : -1.0f;

	float b1 = deltaCrossDir * signW - GetHalfWidth();
	float b2 = deltaDotDir * signL - GetHalfLength();
	if( b1 * lineProjL_abs > b2 * lineProjW_abs )
	{
		outEnter = lineProjW_abs > std::numeric_limits<float>::epsilon() ? b1 / lineProjW_abs : 0;
		outEnterNormal = lineProjW > 0 ?
			vec2d(-GetDirection().y, GetDirection().x) : vec2d(GetDirection().y, -GetDirection().x);
	}
	else
	{
		outEnter = lineProjL_abs > std::numeric_limits<float>::epsilon() ? b2 / lineProjL_abs : 0;
		outEnterNormal = lineProjL > 0 ? -GetDirection() : GetDirection();
	}

	float b1e = deltaCrossDir * signW + GetHalfWidth();
	float b2e = deltaDotDir * signL + GetHalfLength();
	if( b1e * lineProjL_abs < b2e * lineProjW_abs )
	{
		outExit = lineProjW_abs > std::numeric_limits<float>::epsilon() ? b1e / lineProjW_abs : 0;
	}
	else
	{
		outExit = lineProjL_abs > std::numeric_limits<float>::epsilon() ? b2e / lineProjL_abs : 0;
	}

	return true;
}

bool GC_RigidBodyStatic::CollideWithRect(const vec2d &rectHalfSize, const vec2d &rectCenter, const vec2d &rectDirection,
                                         vec2d &outWhere, vec2d &outNormal, float &outDepth)
{
	assert(!_isnan(rectHalfSize.x) && _finite(rectHalfSize.x));
	assert(!_isnan(rectHalfSize.y) && _finite(rectHalfSize.y));
	assert(!_isnan(rectCenter.x) && _finite(rectCenter.x));
	assert(!_isnan(rectCenter.y) && _finite(rectCenter.y));
	assert(!_isnan(rectDirection.x) && _finite(rectDirection.x));
	assert(!_isnan(rectDirection.y) && _finite(rectDirection.y));

	vec2d delta = GetPos() - rectCenter;
	float depth[4];

	//
	// project this to rectDirection axes
	//

	float projL = Vec2dDot(rectDirection, GetDirection());
	float projW = Vec2dCross(rectDirection, GetDirection());
	float projL_abs = fabs(projL);
	float projW_abs = fabs(projW);

	float halfProjRectL = projL_abs * GetHalfWidth() + projW_abs * GetHalfLength();
	float deltaCrossRectDir = Vec2dCross(delta, rectDirection);
	depth[0] = rectHalfSize.y + halfProjRectL - fabs(deltaCrossRectDir);
	if( depth[0] < 0 ) return false;


	float halfProjRectW = projW_abs * GetHalfWidth() + projL_abs * GetHalfLength();
	float deltaDotRectDir = Vec2dDot(delta, rectDirection);
	depth[1] = rectHalfSize.x + halfProjRectW - fabs(deltaDotRectDir);
	if( depth[1] < 0 ) return false;


	//
	// project rectDirection to this axes
	//
	
	float halfProjThisL = projW_abs * rectHalfSize.x + projL_abs * rectHalfSize.y;
	float deltaCrossDir = Vec2dCross(delta, GetDirection());
	depth[2] = GetHalfWidth() + halfProjThisL - fabs(deltaCrossDir);
	if( depth[2] < 0 ) return false;

	float halfProjThisW = projL_abs * rectHalfSize.x + projW_abs * rectHalfSize.y;
	float deltaDotDir = Vec2dDot(delta, GetDirection());
	depth[3] = GetHalfLength() + halfProjThisW - fabs(deltaDotDir);
	if( depth[3] < 0 ) return false;


	//
	// calculate penetration depth
	//

	outDepth = depth[0];
	unsigned int mdIndex = 0;
	for( int i = 1; i < 4; ++i )
	{
		if( depth[i] < outDepth )
		{
			outDepth = depth[i];
			mdIndex = i;
		}
	}
	
	// calc normal
	switch( mdIndex )
	{
	case 0:
		outNormal = deltaCrossRectDir > 0 ?
			vec2d(-rectDirection.y, rectDirection.x) : vec2d(rectDirection.y, -rectDirection.x);
		break;
	case 1:
		outNormal = deltaDotRectDir > 0 ? -rectDirection : rectDirection;
		break;
	case 2:
		outNormal = deltaCrossDir > 0 ?
			vec2d(-GetDirection().y, GetDirection().x) : vec2d(GetDirection().y, -GetDirection().x);
		break;
	case 3:
		outNormal = deltaDotDir > 0 ? -GetDirection() : GetDirection();
		break;
	default:
		assert(false);
	}

//	int group = mdIndex/2;
//	int ingrp = mdIndex%2;
//	int neighbor = group*2 + 1 - ingrp


	// contact manifold

	float xx, xy, yx, yy;
	float sign;
	vec2d center;
	if( mdIndex < 2 )
	{
		xx = GetHalfLength()*GetDirection().x;
		xy = GetHalfLength()*GetDirection().y;
		yx = GetHalfWidth()*GetDirection().x;
		yy = GetHalfWidth()*GetDirection().y;
		center = GetPos();
		sign = -1;
	}
	else
	{
		xx = rectHalfSize.x*rectDirection.x;
		xy = rectHalfSize.x*rectDirection.y;
		yx = rectHalfSize.y*rectDirection.x;
		yy = rectHalfSize.y*rectDirection.y;
		center = rectCenter;
		sign = 1;
	}

	vec2d v[4] = 
	{
		vec2d(xx - yy, yx + xy),
		vec2d(xx + yy, -yx + xy),
		vec2d(-xx - yy, yx - xy),
		vec2d(-xx + yy, -yx - xy)
	};
	unsigned int idx;
	float mindot = 1e30;
	for( unsigned int i = 0; i < 4; ++i )
	{
		float dot = sign*Vec2dDot(outNormal, v[i]);
		if( mindot > dot )
		{
			mindot = dot;
			idx = i;
		}
	}

	if( projL_abs < 1e-3 || projW_abs < 1e-3 )
	{
		// for edge-edge collision find second closest point
		mindot = 1e30;
		unsigned int idx2;
		for( unsigned int i = 0; i < 4; ++i )
		{
			if( i != idx )
			{
				float dot = sign*Vec2dDot(outNormal, v[i]);
				if( mindot > dot )
				{
					mindot = dot;
					idx2 = i;
				}
			}
		}

		outWhere = center + (v[idx] + v[idx2]) * 0.5f;
	}
	else
	{
		outWhere = center + v[idx];
	}


	return true;
}

void GC_RigidBodyStatic::SetHealth(float cur, float max)
{
	assert(cur <= max);
	_health = cur;
	_health_max = max;
}

void GC_RigidBodyStatic::SetHealthCur(float hp)
{
	assert(hp <= _health_max);
	_health = hp;
}

void GC_RigidBodyStatic::SetHealthMax(float hp)
{
	assert(hp >= _health);
	_health_max = hp;
}

void GC_RigidBodyStatic::OnDestroy()
{
	PulseNotify(NOTIFY_RIGIDBODY_DESTROY);
	if( !_scriptOnDestroy.empty() )
	{
		script_exec(g_env.L, _scriptOnDestroy.c_str());
	}
}

bool GC_RigidBodyStatic::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	assert(!IsKilled());

	if( CheckFlags(GC_FLAG_RBSTATIC_DESTROYED) )
	{
		return true;
	}

	if( _health_max > 0 )
	{
		SetHealthCur(GetHealth() - damage);

		if( !_scriptOnDamage.empty() )
		{
			SafePtr<GC_Object> refHolder(this);
			script_exec(g_env.L, _scriptOnDamage.c_str());
			if( IsKilled() )
			{
				return true;
			}
		}

		if( GetHealth() <= 0 )
		{
			SafePtr<GC_Object> refHolder(this);
			SetFlags(GC_FLAG_RBSTATIC_DESTROYED, true);
			OnDestroy();
			Kill();
			return true;
		}
	}
	return false;
}

void GC_RigidBodyStatic::AlignToTexture()
{
	SetSize(GetSpriteHeight(), GetSpriteWidth());
}

void GC_RigidBodyStatic::SetSize(float width, float length)
{
	_width = width;
	_length = length;
	_radius = sqrt(width*width + length*length) / 2;
}

void GC_RigidBodyStatic::MapExchange(MapFile &f)
{
	GC_2dSprite::MapExchange(f);

	MAP_EXCHANGE_FLOAT(  health,     _health,     GetDefaultHealth());
	MAP_EXCHANGE_FLOAT(  health_max, _health_max, GetDefaultHealth());
	MAP_EXCHANGE_STRING( on_destroy, _scriptOnDestroy, "");
	MAP_EXCHANGE_STRING( on_damage,  _scriptOnDamage,  "");

	if( f.loading() )
	{
		_health = __min(_health, _health_max);
	}
}

void GC_RigidBodyStatic::Serialize(SaveFile &f)
{
	GC_2dSprite::Serialize(f);

	f.Serialize(_scriptOnDestroy);
	f.Serialize(_scriptOnDamage);
	f.Serialize(_health);
	f.Serialize(_health_max);
	f.Serialize(_radius);
	f.Serialize(_width);
	f.Serialize(_length);

	if( !IsKilled() && f.loading() && GetPassability() > 0 )
		g_level->_field.ProcessObject(this, true);

	if( !IsKilled() && f.loading() )
		AddContext(&g_level->grid_rigid_s);
}

void GC_RigidBodyStatic::Kill()
{
	if( GetPassability() > 0 )
		g_level->_field.ProcessObject(this, false);
	GC_2dSprite::Kill();
}


PropertySet* GC_RigidBodyStatic::NewPropertySet()
{
	return new MyPropertySet(this);
}

GC_RigidBodyStatic::MyPropertySet::MyPropertySet(GC_Object *object)
  : BASE(object)
  , _propOnDestroy( ObjectProperty::TYPE_STRING,   "on_destroy"  )
  , _propOnDamage(  ObjectProperty::TYPE_STRING,   "on_damage"   )
  , _propHealth(    ObjectProperty::TYPE_FLOAT,    "health"      )
  , _propMaxHealth( ObjectProperty::TYPE_FLOAT,    "max_health"  )
{
	_propMaxHealth.SetFloatRange(0, 100000);
	_propHealth.SetFloatRange(0, 100000);
}

int GC_RigidBodyStatic::MyPropertySet::GetCount() const
{
	return BASE::GetCount() + 4;
}

ObjectProperty* GC_RigidBodyStatic::MyPropertySet::GetProperty(int index)
{
	if( index < BASE::GetCount() )
		return BASE::GetProperty(index);

	switch( index - BASE::GetCount() )
	{
	case 0: return &_propOnDestroy;
	case 1: return &_propOnDamage;
	case 2: return &_propHealth;
	case 3: return &_propMaxHealth;
	}

	assert(false);
	return NULL;
}

void GC_RigidBodyStatic::MyPropertySet::MyExchange(bool applyToObject)
{
	BASE::MyExchange(applyToObject);

	GC_RigidBodyStatic *tmp = static_cast<GC_RigidBodyStatic *>(GetObject());

	if( applyToObject )
	{
		tmp->_scriptOnDestroy = _propOnDestroy.GetStringValue();
		tmp->_scriptOnDamage  = _propOnDamage.GetStringValue();
		tmp->SetHealth( __min(_propMaxHealth.GetFloatValue(), _propHealth.GetFloatValue()),
		                _propMaxHealth.GetFloatValue() );
	}
	else
	{
		_propHealth.SetFloatValue(tmp->GetHealth());
		_propMaxHealth.SetFloatValue(tmp->GetHealthMax());
		_propOnDestroy.SetStringValue(tmp->_scriptOnDestroy);
		_propOnDamage.SetStringValue(tmp->_scriptOnDamage);
	}
}

///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Wall)
{
	ED_LAND("wall_brick", "obj_wall_brick",  2 );
	return true;
}

GC_Wall::GC_Wall(float xPos, float yPos)
  : GC_RigidBodyStatic()
{
	AddContext(&g_level->grid_walls);
	SetZ(Z_WALLS);
	SetHealth(50, 50);

	SetTexture("brick_wall");

	AlignToTexture();
	MoveTo( vec2d(xPos, yPos) );

	g_level->_field.ProcessObject(this, true);
}

GC_Wall::GC_Wall(FromFile)
  : GC_RigidBodyStatic(FromFile())
{
}

GC_Wall::~GC_Wall()
{
}

static const vec2d angles[4] = {vec2d(5*PI4), vec2d(7*PI4), vec2d(PI4), vec2d(3*PI4)};

int GC_Wall::GetOutline(vec2d *vertices) const
{
	const vec2d &c = GetPos();
	const vec2d &d = GetDirection();
	float hl = GetHalfLength();
	float hw = GetHalfWidth();
	const float sx[4] = { 1, -1, -1,  1 };
	const float sy[4] = { 1,  1, -1, -1 };

	// a corner wall is the half of the square on the side of its diagonal (see CollideWithLine)
	unsigned int corner = GetCorner();
	vec2d diagonal = corner ? Vec2dAddDirection(angles[corner - 1], d) : vec2d(0, 0);

	int n = 0;
	for( int i = 0; i < 4; ++i )
	{
		float x = sx[i] * hl, y = sy[i] * hw;
		vec2d v(c.x + x * d.x - y * d.y, c.y + x * d.y + y * d.x);
		if( !corner || Vec2dDot(v - c, diagonal) > -0.01f * (hl + hw) )
			vertices[n++] = v;
	}
	return n;
}

bool GC_Wall::CollideWithLine(const vec2d &lineCenter, const vec2d &lineDirection, vec2d &outEnterNormal, float &outEnter, float &outExit)
{
	assert(!_isnan(lineCenter.x) && _finite(lineCenter.x));
	assert(!_isnan(lineCenter.y) && _finite(lineCenter.y));
	assert(!_isnan(lineDirection.x) && _finite(lineDirection.x));
	assert(!_isnan(lineDirection.y) && _finite(lineDirection.y));

	unsigned int corner = GetCorner();
	if( corner )
	{
		vec2d delta = GetPos() - lineCenter;

		//
		// project lineDirection to triangle axes
		//

		float lineProjL = Vec2dDot(lineDirection, GetDirection());
		float lineProjL_abs = fabs(lineProjL);
		float deltaDotDir = Vec2dDot(delta, GetDirection());
		if( fabs(deltaDotDir) > lineProjL_abs / 2 + GetHalfLength() )
			return false;

		float lineProjW = Vec2dCross(lineDirection, GetDirection());
		float lineProjW_abs = fabs(lineProjW);
		float deltaCrossDir = Vec2dCross(delta, GetDirection());
		if( fabs(deltaCrossDir) > lineProjW_abs / 2 + GetHalfWidth() )
			return false;

		vec2d diagonal = Vec2dAddDirection(angles[corner-1], GetDirection());
		float halfDiag = sqrt(GetHalfWidth()*GetHalfWidth() + GetHalfLength()*GetHalfLength());
		float lineProjD = Vec2dDot(lineDirection, diagonal);
		float lineProjD_abs = fabs(lineProjD);
		float deltaDotDiagonal = Vec2dDot(delta, diagonal);
		if( fabs(deltaDotDiagonal + halfDiag / 2) > lineProjD_abs / 2 + halfDiag / 2 )
			return false;

		//
		// project triangle to lineDirection axis
		//

		float halfProjLineW = lineProjL_abs * GetHalfWidth();
		float halfProjLineL = lineProjW_abs * GetHalfLength();
		float halfProjLineD = lineProjD_abs * halfDiag;
		float halfProjLine = std::max(halfProjLineW, std::max(halfProjLineL, halfProjLineD));
		float dirLen = lineDirection.len();
		vec2d offset = diagonal * (halfProjLineW + halfProjLineL - halfProjLine);
		if( fabs(Vec2dCross(delta * dirLen + offset, lineDirection)) > halfProjLine * dirLen )
			return false;

		//
		// calc intersection points and normal
		//

		float signW = lineProjW > 0 ? 1.0f : -1.0f;
		float signL = lineProjL > 0 ? 1.0f : -1.0f;

		float bW = deltaCrossDir * signW - GetHalfWidth();
		float bL = deltaDotDir * signL - GetHalfLength();
		float bD = deltaDotDiagonal;

		if( lineProjD > 0 && bD * lineProjW_abs > bW * lineProjD_abs && bD * lineProjL_abs > bL * lineProjD_abs )
		{
			outEnter = lineProjD_abs > 0 ? bD / lineProjD_abs : 0;
			outEnterNormal = -diagonal;
		}
		else if( bW * lineProjL_abs > bL * lineProjW_abs )
		{
			outEnter = lineProjW_abs > 0 ? bW / lineProjW_abs : 0;
			outEnterNormal = lineProjW > 0 ?
				vec2d(-GetDirection().y, GetDirection().x) : vec2d(GetDirection().y, -GetDirection().x);
		}
		else
		{
			outEnter = lineProjL_abs > 0 ? bL / lineProjL_abs : 0;
			outEnterNormal = lineProjL > 0 ? -GetDirection() : GetDirection();
		}

		float bWe = deltaCrossDir * signW + GetHalfWidth();
		float bLe = deltaDotDir * signL + GetHalfLength();
		float bDe = -deltaDotDiagonal;

		if( lineProjD < 0 && bDe * lineProjW_abs < bWe * lineProjD_abs && bDe * lineProjL_abs < bLe * lineProjD_abs )
		{
			outExit = lineProjD_abs > 0 ? bDe / lineProjD_abs : 0;
		}
		else if( bWe * lineProjL_abs < bLe * lineProjW_abs )
		{
			outExit = lineProjW_abs > 0 ? bWe / lineProjW_abs : 0;
		}
		else
		{
			outExit = lineProjL_abs > 0 ? bLe / lineProjL_abs : 0;
		}

		return true;
	}
	else
	{
		return __super::CollideWithLine(lineCenter, lineDirection, outEnterNormal, outEnter, outExit);
	}
}

bool GC_Wall::CollideWithRect(const vec2d &rectHalfSize, const vec2d &rectCenter, const vec2d &rectDirection, vec2d &outWhere, vec2d &outNormal, float &outDepth)
{
	assert(!_isnan(rectHalfSize.x) && _finite(rectHalfSize.x));
	assert(!_isnan(rectHalfSize.y) && _finite(rectHalfSize.y));
	assert(!_isnan(rectCenter.x) && _finite(rectCenter.x));
	assert(!_isnan(rectCenter.y) && _finite(rectCenter.y));
	assert(!_isnan(rectDirection.x) && _finite(rectDirection.x));
	assert(!_isnan(rectDirection.y) && _finite(rectDirection.y));

	unsigned int corner = GetCorner();
	if( corner )
	{
		vec2d delta = GetPos() - rectCenter;
		float depth[5];

		float projL = Vec2dDot(rectDirection, GetDirection());
		float projW = Vec2dCross(rectDirection, GetDirection());
		float projL_abs = fabs(projL);
		float projW_abs = fabs(projW);

		//
		// project rectDirection to this axes
		//

		float halfProjThisL = projW_abs * rectHalfSize.x + projL_abs * rectHalfSize.y;
		float deltaCrossDir = Vec2dCross(delta, GetDirection());
		depth[2] = GetHalfWidth() + halfProjThisL - fabs(deltaCrossDir);
		if( depth[2] < 0 ) return false;

		float halfProjThisW = projL_abs * rectHalfSize.x + projW_abs * rectHalfSize.y;
		float deltaDotDir = Vec2dDot(delta, GetDirection());
		depth[3] = GetHalfLength() + halfProjThisW - fabs(deltaDotDir);
		if( depth[3] < 0 ) return false;

		vec2d diagonal = Vec2dAddDirection(angles[corner-1], GetDirection());
		float halfDiag = sqrt(GetHalfWidth()*GetHalfWidth() + GetHalfLength()*GetHalfLength());
		float deltaDotDiag = Vec2dDot(delta, diagonal);
		float projLd = Vec2dDot(rectDirection, diagonal);
		float projWd = Vec2dCross(rectDirection, diagonal);
		float projLd_abs = fabs(projLd);
		float projWd_abs = fabs(projWd);
		float halfProjThisD = projLd_abs * rectHalfSize.x + projWd_abs * rectHalfSize.y;
		depth[4] = halfDiag/2 + halfProjThisD - fabs(deltaDotDiag + halfDiag/2);
		if( depth[4] < 0 ) return false;


		//
		// project this to rectDirection axes
		//

		float halfProjLineWp = projW_abs * GetHalfWidth();
		float halfProjLineLp = projL_abs * GetHalfLength();
		float halfProjLineDp = projLd_abs * halfDiag;
		float halfProjRectL = std::max(halfProjLineWp, std::max(halfProjLineLp, halfProjLineDp));
		vec2d offsetL = diagonal * (halfProjLineWp + halfProjLineLp - halfProjRectL);

		float deltaCrossRectDir = Vec2dCross(delta, rectDirection);
		depth[0] = rectHalfSize.y + halfProjRectL - fabs(Vec2dCross(delta+offsetL, rectDirection));
		if( depth[0] < 0 ) return false;


		float halfProjLineW = projL_abs * GetHalfWidth();
		float halfProjLineL = projW_abs * GetHalfLength();
		float halfProjLineD = projWd_abs * halfDiag;
		float halfProjRectW = std::max(halfProjLineW, std::max(halfProjLineL, halfProjLineD));
		vec2d offsetW = diagonal * (halfProjLineW + halfProjLineL - halfProjRectW);

		float deltaDotRectDir = Vec2dDot(delta, rectDirection);
		depth[1] = rectHalfSize.x + halfProjRectW - fabs(Vec2dDot(delta+offsetW, rectDirection));
		if( depth[1] < 0 ) return false;


		//
		// calculate penetration depth
		//

		outDepth = depth[0];
		unsigned int mdIndex = 0;
		for( int i = 1; i < 5; ++i )
		{
			if( depth[i] < outDepth )
			{
				outDepth = depth[i];
				mdIndex = i;
			}
		}
		
		// calc normal
		switch( mdIndex )
		{
		case 0:
			outNormal = deltaCrossRectDir > 0 ?
				vec2d(-rectDirection.y, rectDirection.x) : vec2d(rectDirection.y, -rectDirection.x);
			break;
		case 1:
			outNormal = deltaDotRectDir > 0 ? -rectDirection : rectDirection;
			break;
		case 2:
			outNormal = deltaCrossDir > 0 ?
				vec2d(-GetDirection().y, GetDirection().x) : vec2d(GetDirection().y, -GetDirection().x);
			break;
		case 3:
			outNormal = deltaDotDir > 0 ? -GetDirection() : GetDirection();
			break;
		case 4:
			outNormal = -diagonal;
			break;
		default:
			assert(false);
		}


		// contact manifold
		float xx, xy, yx, yy;
		float sign;
		vec2d center;
		unsigned int vcount = 0;
		vec2d v[4];
		if( mdIndex < 2 )
		{
			xx = GetHalfLength()*GetDirection().x;
			xy = GetHalfLength()*GetDirection().y;
			yx = GetHalfWidth()*GetDirection().x;
			yy = GetHalfWidth()*GetDirection().y;
			center = GetPos();
			sign = -1;

			if(corner != 1) v[vcount++].Set(xx - yy, yx + xy);
			if(corner != 4) v[vcount++].Set(xx + yy, -yx + xy);
			if(corner != 2) v[vcount++].Set(-xx - yy, yx - xy);
			if(corner != 3) v[vcount++].Set(-xx + yy, -yx - xy);
		}
		else
		{
			xx = rectHalfSize.x*rectDirection.x;
			xy = rectHalfSize.x*rectDirection.y;
			yx = rectHalfSize.y*rectDirection.x;
			yy = rectHalfSize.y*rectDirection.y;
			center = rectCenter;
			sign = 1;

			vcount = 4;
			v[0].Set(xx - yy, yx + xy);
			v[1].Set(xx + yy, -yx + xy);
			v[2].Set(-xx - yy, yx - xy);
			v[3].Set(-xx + yy, -yx - xy);
		}

		unsigned int idx;
		float mindot = 1e30;
		for( unsigned int i = 0; i < vcount; ++i )
		{
			float dot = sign*Vec2dDot(outNormal, v[i]);
			if( mindot > dot )
			{
				mindot = dot;
				idx = i;
			}
		}

		if( projLd_abs < 1e-3 || projWd_abs < 1e-3 || projL_abs < 1e-3 || projW_abs < 1e-3 )
		{
			// for edge-edge collision find second closest point
			mindot = 1e30;
			unsigned int idx2;
			for( unsigned int i = 0; i < vcount; ++i )
			{
				if( i != idx )
				{
					float dot = sign*Vec2dDot(outNormal, v[i]);
					if( mindot > dot )
					{
						mindot = dot;
						idx2 = i;
					}
				}
			}

			outWhere = center + (v[idx] + v[idx2]) * 0.5f;
		}
		else
		{
			outWhere = center + v[idx];
		}

		return true;
	}
	else
	{
		return __super::CollideWithRect(rectHalfSize, rectCenter, rectDirection, outWhere, outNormal, outDepth);
	}
}

void GC_Wall::Kill()
{
	SetCorner(0);
	GC_RigidBodyStatic::Kill();
}

void GC_Wall::MapExchange(MapFile &f)
{
	GC_RigidBodyStatic::MapExchange(f);
	int corner = GetCorner();
	int style = GetStyle();
	MAP_EXCHANGE_INT(corner, corner, 0);
	MAP_EXCHANGE_INT(style, style, 0);

	if( f.loading() )
	{
		SetCorner(corner % 5);
		SetStyle(style % 4);
	}
}

void GC_Wall::Serialize(SaveFile &f)
{
	GC_RigidBodyStatic::Serialize(f);

	if( !IsKilled() && f.loading() )
	{
		AddContext(&g_level->grid_walls);
		if( CheckFlags(GC_FLAG_WALL_CORNER_ALL) )
		{
			vec2d p = GetPos() / CELL_SIZE;
			int x;
			int y;
			switch( GetCorner() )
			{
			case 0:
				break;
			case 1:
				x = int(p.x+1);
				y = int(p.y+1);
				break;
			case 2:
				x = int(p.x);
				y = int(p.y + 1);
				break;
			case 3:
				x = int(p.x + 1);
				y = int(p.y);
				break;
			case 4:
				x = int(p.x);
				y = int(p.y);
				break;
			}
			g_level->_field(x, y).RemoveObject(this);
			if( 0 == x || 0 == y || g_level->_field.GetX() - 1 == x || g_level->_field.GetY() - 1 == y )
			{
				g_level->_field(x, y)._prop = 0xFF;
			}
		}
	}
}

void GC_Wall::OnDestroy()
{
	fx::WallDestroy(GetPos(), GetRadius(), true);
	GC_RigidBodyStatic::OnDestroy();
}

bool GC_Wall::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	if( !GC_RigidBodyStatic::TakeDamage(damage, hit, from) && GetHealthMax() > 0 )
	{
		SetFrame((GetFrameCount()-1)-int((float)(GetFrameCount()-1)*GetHealth()/GetHealthMax()));
		if( damage >= DAMAGE_BULLET )
			fx::WallChip(hit, GetPos());
		return false;
	}
	return true;
}

void GC_Wall::SetCorner(unsigned int index) // 0 means normal view
{
	assert(index < 5);
	static const DWORD flags[] = {
		0,
		GC_FLAG_WALL_CORNER_1,
		GC_FLAG_WALL_CORNER_2,
		GC_FLAG_WALL_CORNER_3,
		GC_FLAG_WALL_CORNER_4
	};

	vec2d p = GetPos() / CELL_SIZE;
	if( CheckFlags(GC_FLAG_WALL_CORNER_ALL) )
	{
		int x;
		int y;
		switch( GetCorner() )
		{
		case 0:
			break;
		case 1:
			x = int(p.x+1);
			y = int(p.y+1);
			break;
		case 2:
			x = int(p.x);
			y = int(p.y + 1);
			break;
		case 3:
			x = int(p.x + 1);
			y = int(p.y);
			break;
		case 4:
			x = int(p.x);
			y = int(p.y);
			break;
		}
		g_level->_field(x, y).AddObject(this);
	}

	SetFlags(GC_FLAG_WALL_CORNER_ALL, false);
	SetFlags(flags[index], true);

	SetTexture(GetCornerTexture(index));
	AlignToTexture();

	if( CheckFlags(GC_FLAG_WALL_CORNER_ALL) )
	{
		int x;
		int y;
		switch( GetCorner() )
		{
		case 0:
			break;
		case 1:
			x = int(p.x+1);
			y = int(p.y+1);
			break;
		case 2:
			x = int(p.x);
			y = int(p.y + 1);
			break;
		case 3:
			x = int(p.x + 1);
			y = int(p.y);
			break;
		case 4:
			x = int(p.x);
			y = int(p.y);
			break;
		}
		g_level->_field(x, y).RemoveObject(this);
		if( 0 == x || 0 == y || g_level->_field.GetX() - 1 == x || g_level->_field.GetY() - 1 == y )
		{
			g_level->_field(x, y)._prop = 0xFF;
		}
	}
}

unsigned int GC_Wall::GetCorner(void) const
{
	switch( GetFlags() & GC_FLAG_WALL_CORNER_ALL )
	{
	default: assert(false);
	case 0:                     return 0;
	case GC_FLAG_WALL_CORNER_1: return 1;
	case GC_FLAG_WALL_CORNER_2: return 2;
	case GC_FLAG_WALL_CORNER_3: return 3;
	case GC_FLAG_WALL_CORNER_4: return 4;
	}
}

void GC_Wall::SetStyle(int style) // 0-3
{
	assert(style >= 0 && style < 4);
	static const int s[] = 
	{
		0, 
		GC_FLAG_WALL_STYLE_BIT_0,
		GC_FLAG_WALL_STYLE_BIT_1,
		GC_FLAG_WALL_STYLE_BIT_0|GC_FLAG_WALL_STYLE_BIT_1
	};
	SetFlags(GC_FLAG_WALL_STYLE_BIT_0|GC_FLAG_WALL_STYLE_BIT_1, false);
	SetFlags(s[style], true);
}

int GC_Wall::GetStyle() const
{
	switch( GetFlags() & (GC_FLAG_WALL_STYLE_BIT_0|GC_FLAG_WALL_STYLE_BIT_1) )
	{
	case GC_FLAG_WALL_STYLE_BIT_0:
		return 1;
	case GC_FLAG_WALL_STYLE_BIT_1:
		return 2;
	case GC_FLAG_WALL_STYLE_BIT_0|GC_FLAG_WALL_STYLE_BIT_1:
		return 3;
	}
	return 0;
}

const char* GC_Wall::GetCornerTexture(int i)
{
	assert(i >=0 && i < 5);
	static const char* tex[] = {
		"brick_wall",
		"brick_lt",
		"brick_rt",
		"brick_rb",
		"brick_lb"
	};
	return tex[i];
}

void GC_Wall::EditorAction()
{
	GC_2dSprite::EditorAction();
	SetCorner((GetCorner() + 1) % 5);
}


PropertySet* GC_Wall::NewPropertySet()
{
	return new MyPropertySet(this);
}

GC_Wall::MyPropertySet::MyPropertySet(GC_Object *object)
  : BASE(object)
  , _propCorner( ObjectProperty::TYPE_INTEGER,   "corner"  )
  , _propStyle(  ObjectProperty::TYPE_INTEGER,   "style"   )
{
	_propCorner.SetIntRange(0, 4);
	_propStyle.SetIntRange(0, 3);
}

int GC_Wall::MyPropertySet::GetCount() const
{
	return BASE::GetCount() + 2;
}

ObjectProperty* GC_Wall::MyPropertySet::GetProperty(int index)
{
	if( index < BASE::GetCount() )
		return BASE::GetProperty(index);

	switch( index - BASE::GetCount() )
	{
	case 0: return &_propCorner;
	case 1: return &_propStyle;
	}

	assert(false);
	return NULL;
}

void GC_Wall::MyPropertySet::MyExchange(bool applyToObject)
{
	BASE::MyExchange(applyToObject);

	GC_Wall *tmp = static_cast<GC_Wall *>(GetObject());

	if( applyToObject )
	{
		tmp->SetCorner(_propCorner.GetIntValue());
		tmp->SetStyle(_propStyle.GetIntValue());
	}
	else
	{
		_propCorner.SetIntValue(tmp->GetCorner());
		_propStyle.SetIntValue(tmp->GetStyle());
	}
}

///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Wall_Concrete)
{
	ED_LAND("wall_concrete", "obj_wall_concrete", 1 );
	return true;
}

GC_Wall_Concrete::GC_Wall_Concrete(float xPos, float yPos)
  : GC_Wall(xPos, yPos)
{
	g_level->_field.ProcessObject(this, false);

	SetTexture("concrete_wall");
	AlignToTexture();

	SetFrame(rand() % GetFrameCount());

	g_level->_field.ProcessObject(this, true);
}

bool GC_Wall_Concrete::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	if( damage >= DAMAGE_BULLET )
	{
		fx::HitSound(hit, 256);
	}
	return false;
}

const char* GC_Wall_Concrete::GetCornerTexture(int i)
{
	assert(i >=0 && i < 5);
	static const char* tex[] = {
		"concrete_wall",
		"concrete_lt",
		"concrete_rt",
		"concrete_rb",
		"concrete_lb"
	};
	return tex[i];
}

///////////////////////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_SlidingDoor)
{
	ED_ACTOR("sliding_door", "obj_sliding_door", 1, 3*CELL_SIZE, CELL_SIZE, CELL_SIZE, CELL_SIZE/2);
	return true;
}

IMPLEMENT_SELF_REGISTRATION(GC_SlidingDoorVertical)
{
	ED_ACTOR("sliding_door_v", "obj_sliding_door_v", 1, CELL_SIZE, 3*CELL_SIZE, CELL_SIZE, CELL_SIZE/2);
	return true;
}

GC_SlidingDoor::GC_SlidingDoor(float x, float y)
	: GC_Wall_Concrete(x, y)
{
	// The concrete constructor inserted a single solid tile in the navigation grid.
	g_level->_field.ProcessObject(this, false);
	SetTexture("sliding_door");
	SetSize(CELL_SIZE, 3*CELL_SIZE);
	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FIXED);
}

void GC_SlidingDoor::Serialize(SaveFile &f)
{
	GC_Wall_Concrete::Serialize(f);
	f.Serialize(_opening);
	f.Serialize(_hold);
}

float GC_SlidingDoor::OpeningStep(float dt) const
{
	const vec2d axis = GetDirection();
	float step = 0;
	FOREACH(g_level->GetList(LIST_vehicles), GC_Vehicle, tank)
	{
		if (tank->IsKilled()) continue;
		const vec2d delta = tank->GetPos() - GetPos();
		if (delta.sqr() > 16*CELL_SIZE*CELL_SIZE) continue;
		// Project the hull onto the doorway axes. Measure from its leading
		// edge, so approaching either leaf sideways works too.
		const float c = fabsf(Vec2dDot(tank->GetDirection(), axis));
		const float s = fabsf(Vec2dCross(tank->GetDirection(), axis));
		const float len = tank->GetHalfLength(), w = tank->GetHalfWidth();
		if (fabsf(Vec2dDot(delta, axis)) > GetHalfLength() + c*len + s*w) continue;
		const float side = Vec2dCross(delta, axis);
		const float gap = fabsf(side) - GetHalfWidth() - s*len - c*w;
		if (gap > 0.75f * (2*len)) continue;

		// Keep the normal animation for slow traffic. For a fast approach,
		// finish by the tick the leading edge will reach the doorway.
		step = std::max(step, dt / 0.15f);
		const float travel = Vec2dCross(tank->_lv, axis) * (side < 0 ? dt : -dt);
		if (travel > 0)
		{
			const float ticks = std::max(1.f, ceilf((gap - 1.f) / travel));
			step = std::max(step, (1.f - _opening) / ticks);
		}
		if (_opening == 1 || step >= 1.f - _opening) break;
	}
	return step;
}

bool GC_SlidingDoor::BlockedByCrate() const
{
	PtrList<ObjectList> nearby;
	g_level->grid_rigid_s.OverlapPoint(nearby, GetPos()/LOCATION_SIZE);
	for (auto it = nearby.begin(); it != nearby.end(); ++it)
	{
		FOREACH(**it, GC_RigidBodyStatic, body)
		{
			auto *crate = dynamic_cast<GC_Crate*>(body);
			if (!crate || crate->IsKilled()) continue;
			vec2d point, normal;
			float depth;
			if (crate->CollideWithRect(vec2d(GetHalfLength(), GetHalfWidth()),
				GetPos(), GetDirection(), point, normal, depth)) return true;
		}
	}
	return false;
}

void GC_SlidingDoor::TimeStepFixed(float dt)
{
	const float openingStep = OpeningStep(dt);
	if (openingStep > 0) _hold = 0.4f;
	else _hold = std::max(0.f, _hold - dt);
	if (_hold == 0 && _opening == 0) return;
	if (_hold == 0 && _opening == 1 && BlockedByCrate()) return;

	// Only the fully retracted (green) frame permits sight, fire and movement.
	const float step = std::max(openingStep, dt / 0.15f);
	_opening = _hold > 0 ? std::min(1.f, _opening + step) : std::max(0.f, _opening - step);
	SetFrame(int(_opening * (GetFrameCount() - 1)));
	SetFlags(GC_FLAG_RBSTATIC_PHANTOM, _opening == 1);
}

bool GC_SlidingDoor::CollideWithRect(const vec2d &halfSize, const vec2d &center, const vec2d &dir,
	vec2d &where, vec2d &normal, float &depth)
{
	return !CheckFlags(GC_FLAG_RBSTATIC_PHANTOM) &&
		GC_Wall_Concrete::CollideWithRect(halfSize, center, dir, where, normal, depth);
}

IMPLEMENT_SELF_REGISTRATION(GC_Water)
{
	ED_LAND( "water", "obj_water", 0 );
	return true;
}

GC_Water::GC_Water(float xPos, float yPos)
  : GC_RigidBodyStatic()
  , _tile(0)
{
	AddContext( &g_level->grid_water );

	SetZ(Z_WATER);

	SetTexture("water");
	AlignToTexture();

	MoveTo( vec2d(xPos, yPos) );
	SetFrame(4);

	UpdateTile(true);

	SetFlags(GC_FLAG_RBSTATIC_TRACE0, true);

	g_level->_field.ProcessObject(this, true);
}

GC_Water::GC_Water(FromFile)
  : GC_RigidBodyStatic(FromFile())
{
}

GC_Water::~GC_Water()
{
}

void GC_Water::UpdateTile(bool flag)
{
	static char tile1[9] = {5, 6, 7, 4,-1, 0, 3, 2, 1};
	static char tile2[9] = {1, 2, 3, 0,-1, 4, 7, 6, 5};
	///////////////////////////////////////////////////
	FRECT frect;
	GetGlobalRect(frect);
	frect.left   = frect.left / LOCATION_SIZE - 0.5f;
	frect.top    = frect.top  / LOCATION_SIZE - 0.5f;
	frect.right  = frect.right  / LOCATION_SIZE + 0.5f;
	frect.bottom = frect.bottom / LOCATION_SIZE + 0.5f;

	PtrList<ObjectList> receive;
	g_level->grid_water.OverlapRect(receive, frect);
	///////////////////////////////////////////////////
	PtrList<ObjectList>::iterator rit = receive.begin();
	for( ; rit != receive.end(); ++rit )
	{
		ObjectList::iterator it = (*rit)->begin();
		for( ; it != (*rit)->end(); ++it )
		{
			GC_Water *object = (GC_Water *) (*it);
			if( this == object ) continue;

			vec2d dx = (GetPos() - object->GetPos()) / CELL_SIZE;
			if( dx.sqr() < 2.5f )
			{
				int x = int(dx.x + 1.5f);
				int y = int(dx.y + 1.5f);

				object->SetTile(tile1[x + y * 3], flag);
				SetTile(tile2[x + y * 3], flag);
			}
		}
	}
}

void GC_Water::Kill()
{
    UpdateTile(false);
	GC_RigidBodyStatic::Kill();
}

void GC_Water::Serialize(SaveFile &f)
{
	GC_RigidBodyStatic::Serialize(f);

	f.Serialize(_tile);

	if( !IsKilled() && f.loading() )
		AddContext(&g_level->grid_water);
}

void GC_Water::Draw() const
{
	// A continuous 8x8 surface uses world coordinates instead of shore sprites.
	constexpr int tiles = 8;
	if( GetFrameCount() == tiles * tiles )
	{
		const vec2d pos = GetPosPredicted();
		const unsigned column = unsigned(int(pos.x / CELL_SIZE)) % tiles;
		const unsigned row = unsigned(int(pos.y / CELL_SIZE)) % tiles;
		if (_tile != 255 && g_level->IsBattleRoyale())
		{
			// Adjacent water tiles share their corner coverage. The outer
			// half-transparent edge lets the soil show through at the shore.
			const auto &image = g_texman->Get(GetTexture());
			const auto &uv = image.uvFrames[row * tiles + column];
			auto coverage = [&](int neighbors)
			{
				return (_tile & neighbors) == neighbors ? 0xffffffffu : 0x65656565u;
			};
			const float r = CELL_SIZE/2.0f;
			auto *quad = g_render->DrawQuad(image.dev_texture);
			quad[0] = {pos.x-r, pos.y-r, 0, coverage(0x70), uv.left, uv.top};
			quad[1] = {pos.x+r, pos.y-r, 0, coverage(0xc1), uv.right, uv.top};
			quad[2] = {pos.x+r, pos.y+r, 0, coverage(0x07), uv.right, uv.bottom};
			quad[3] = {pos.x-r, pos.y+r, 0, coverage(0x1c), uv.left, uv.bottom};
			return;
		}
		g_texman->DrawSprite(GetTexture(), row * tiles + column, 0xffffffff, pos.x, pos.y, GetDirection());
		return;
	}

	static const float dx[8]   = { 32, 32,  0,-32,-32,-32,  0, 32 };
	static const float dy[8]   = {  0, 32, 32, 32,  0,-32,-32,-32 };
	static const int frames[8] = {  5,  8,  7,  6,  3,  0,  1,  2 };

	vec2d pos = GetPosPredicted();

	for( int i = 0; i < 8; ++i )
	{
		if( 0 == (_tile & (1 << i)) )
		{
			g_texman->DrawSprite(GetTexture(), frames[i], 0xffffffff, pos.x + dx[i], pos.y + dy[i], GetDirection());
		}
	}
	g_texman->DrawSprite(GetTexture(), 4, 0xffffffff, pos.x, pos.y, GetDirection());
}

void GC_Water::SetTile(char nTile, bool value)
{
	assert(0 <= nTile && nTile < 8);

	if( value )
		_tile |= (1 << nTile);
	else
		_tile &= ~(1 << nTile);
}

bool GC_Water::TakeDamage(float damage, const vec2d &hit, GC_Player *from)
{
	return false;
}

///////////////////////////////////////////////////////////////////////////////
// end of file
