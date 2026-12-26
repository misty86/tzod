// light.cpp

#include "stdafx.h"

#include "light.h"

#include "level.h"
#include "RigidBody.h"
#include "macros.h"

#include "config/Config.h"

#include "video/RenderBase.h"

#include "fs/SaveFile.h"
#include "fs/MapFile.h"

#include "core/debug.h"

/////////////////////////////////////////////////////////

float GC_Light::_sintable[SINTABLE_SIZE];

IMPLEMENT_SELF_REGISTRATION(GC_Light)
{
	for( int i = 0; i < SINTABLE_SIZE; ++i )
	{
		_sintable[i] = sinf((float) i / SINTABLE_SIZE * PI2);
	}
	return true;
}

GC_Light::GC_Light(enumLightType type)
  : _memberOf(this)
  , _lampSprite(new GC_EffectSprite())
  , _timeout(0)
  , _aspect(1)
  , _offset(0)
  , _radius(200)
  , _type(type)
  , _lightDirection(1, 0)
  , _intensity(1)
  , _traceOrigin(0, 0)
  , _hasTraceOrigin(false)
  , _lineOfSight(false)
{
	SetActive(true);
	Update();
}

GC_Light::GC_Light(FromFile)
  : GC_Actor(FromFile())
  , _memberOf(this)
  , _traceOrigin(0, 0)
  , _hasTraceOrigin(false)
  , _lineOfSight(false)
{
}

GC_Light::~GC_Light()
{
}

void GC_Light::Serialize(SaveFile &f)
{
	GC_Actor::Serialize(f);

	f.Serialize(_lightDirection);
	f.Serialize(_aspect);
	f.Serialize(_intensity);
	f.Serialize(_offset);
	f.Serialize(_radius);
	f.Serialize(_timeout);
	f.Serialize(_type);
	f.Serialize(_lampSprite);
	f.Serialize(_traceOrigin);
	f.Serialize(_hasTraceOrigin);
	f.Serialize(_lineOfSight);
}

bool GC_Light::DrawShadows() const
{
	const vec2d &origin = GetTraceOrigin();
	return DrawWallShadows(origin, GetRenderRadius() + (GetPos() - origin).len());
}

bool GC_Light::DrawWallShadows(const vec2d &origin, float reach)
{
	// Each wall edge that faces away from the light is extruded away from it; the union of these
	// quads is the shadow. The wall blocks themselves stay lit, so the light touches their tops.
	float extrude = reach * 2 + 64;

	FRECT rt = {
		(origin.x - reach) / LOCATION_SIZE,
		(origin.y - reach) / LOCATION_SIZE,
		(origin.x + reach) / LOCATION_SIZE,
		(origin.y + reach) / LOCATION_SIZE };
	PtrList<ObjectList> receive;
	g_level->grid_walls.OverlapRect(receive, rt);

	// a wall can be in several cells of the grid
	std::set<GC_Wall *> walls;
	for( PtrList<ObjectList>::iterator it = receive.begin(); it != receive.end(); ++it )
	{
		for( ObjectList::iterator wit = (*it)->begin(); wit != (*it)->end(); ++wit )
		{
			GC_Wall *wall = static_cast<GC_Wall *>(*wit);
			if( wall->IsKilled() || wall->CheckFlags(GC_FLAG_RBSTATIC_PHANTOM) )
				continue;
			float hl = wall->GetHalfLength();
			float hw = wall->GetHalfWidth();
			if( (wall->GetPos() - origin).sqr() > (reach + hl + hw) * (reach + hl + hw) )
				continue;
			// the light inside a wall (an explosion on its surface) would shadow everything
			vec2d local = origin - wall->GetPos();
			const vec2d &d = wall->GetDirection();
			if( fabsf(Vec2dDot(local, d)) < hl && fabsf(local.x * d.y - local.y * d.x) < hw )
				continue;
			walls.insert(wall);
		}
	}

	bool started = false;
	for( std::set<GC_Wall *>::const_iterator wit = walls.begin(); wit != walls.end(); ++wit )
	{
		vec2d v[4];
		int n = (*wit)->GetOutline(v); // corner walls are triangles
		vec2d centroid(0, 0);
		for( int i = 0; i < n; ++i )
			centroid += v[i];
		centroid /= (float) n;

		for( int i = 0; i < n; ++i )
		{
			const vec2d &a = v[i];
			const vec2d &b = v[(i + 1) % n];
			vec2d mid = (a + b) * 0.5f;
			if( Vec2dDot(mid - centroid, origin - mid) >= 0 )
				continue; // this edge faces the light

			if( !started )
			{
				g_render->ShadowsBegin();
				started = true;
			}

			vec2d da = a - origin; da.Normalize();
			vec2d db = b - origin; db.Normalize();
			MyVertex *q = g_render->DrawFan(3);
			q[0].x = a.x;                  q[0].y = a.y;
			q[1].x = b.x;                  q[1].y = b.y;
			q[2].x = b.x + db.x * extrude; q[2].y = b.y + db.y * extrude;
			q[3].x = a.x + da.x * extrude; q[3].y = a.y + da.y * extrude;
			for( int k = 0; k < 4; ++k )
			{
				q[k].color.dwColor = 0xffffffff;
				q[k].u = q[k].v = 0;
			}
		}
	}

	if( !started )
		return false;

	// The shadows of neighbouring blocks fall across each other's tops, which cut the walls
	// into dark triangles. A block the light reaches is lit as a whole; a block hidden behind
	// other walls stays dark.
	g_render->ShadowsUnmark();
	for( std::set<GC_Wall *>::const_iterator wit = walls.begin(); wit != walls.end(); ++wit )
	{
		GC_Wall *wall = *wit;
		vec2d v[4];
		int n = wall->GetOutline(v);
		vec2d centroid(0, 0);
		for( int i = 0; i < n; ++i )
			centroid += v[i];
		centroid /= (float) n;

		// lit if the light reaches any of the faces turned to it; a ray to the centre alone
		// grazes the neighbouring blocks of a row and left every other block dark
		bool lit = false;
		for( int i = 0; i < n && !lit; ++i )
		{
			vec2d mid = (v[i] + v[(i + 1) % n]) * 0.5f;
			if( Vec2dDot(mid - centroid, origin - mid) <= 0 )
				continue; // faces away from the light
			vec2d target = mid + (centroid - mid) * 0.1f; // just inside the face
			lit = g_level->HasLineOfSight(origin, target, wall);
		}
		if( !lit )
			continue;

		MyVertex *q = g_render->DrawFan(n - 1);
		for( int i = 0; i < n; ++i )
		{
			q[i].x = v[i].x;
			q[i].y = v[i].y;
			q[i].color.dwColor = 0xffffffff;
			q[i].u = q[i].v = 0;
		}
	}

	g_render->ShadowsEnd();
	return true;
}

void GC_Light::MapExchange(MapFile &f)
{
	GC_Actor::MapExchange(f);
}

bool GC_Light::Illuminates(const vec2d &point) const
{
	// Only record objects where the light is strong enough to make them out.
	constexpr float threshold = 0.08f;
	if( _intensity <= threshold ) return false;
	const float extent = 1 - threshold / _intensity;
	const vec2d delta = point - GetPos();
	const float along = Vec2dDot(delta, _lightDirection);
	const float across = Vec2dCross(_lightDirection, delta);
	if( LIGHT_DIRECT == _type )
	{
		const float end = along - std::clamp(along, 0.0f, _radius);
		const float reach = _offset * extent;
		return end * end + across * across < reach * reach;
	}
	if( LIGHT_POINT == _type )
	{
		const float reach = _radius * extent;
		return delta.sqr() < reach * reach;
	}

	// The spotlight tapers from its origin towards the rim of its ellipse.
	const float x = along / extent - _offset;
	const float y = across / (extent * _aspect);
	return x * x + y * y < _radius * _radius;
}

void GC_Light::Shine() const
{
	if( !IsActive() ) return;

	bool shadows = g_conf.g_lightshadows.Get() && g_render->HasStencil() && LIGHT_DIRECT != _type && DrawShadows();
//	_FpsCounter::Inst()->OneMoreLight();

	MyVertex *v;
	float x,y;

	SpriteColor color;
	color.dwColor = 0x00000000;
	color.a = (BYTE) __max(0, __min(255, int(255.0f * _intensity)));

	switch( _type )
	{
	case LIGHT_POINT:
		v = g_render->DrawFan(SINTABLE_SIZE>>1);
		v[0].color = color;
		v[0].x = GetPos().x;
		v[0].y = GetPos().y;
		for( int i = 0; i < SINTABLE_SIZE>>1; i++ )
		{
			v[i+1].x = GetPos().x + _radius * _sintable[(i<<1)+(SINTABLE_SIZE>>2) & SINTABLE_MASK];
			v[i+1].y = GetPos().y + _radius * _sintable[i<<1];
			v[i+1].color.dwColor = 0x00000000;
		}
		break;
	case LIGHT_SPOT:
		v = g_render->DrawFan(SINTABLE_SIZE);
		v[0].color = color;
		v[0].x = GetPos().x;
		v[0].y = GetPos().y;
		for( int i = 0; i < SINTABLE_SIZE; i++ )
		{
			x = _offset + _radius * _sintable[i+(SINTABLE_SIZE>>2) & SINTABLE_MASK];
			y = _radius * _sintable[i] * _aspect;
			v[i+1].x = GetPos().x + x*_lightDirection.x - y*_lightDirection.y;
			v[i+1].y = GetPos().y + y*_lightDirection.x + x*_lightDirection.y;
			v[i+1].color.dwColor = 0x00000000;
		}
		break;
	case LIGHT_DIRECT:
		v = g_render->DrawFan((SINTABLE_SIZE>>2)+4);
		v[0].color = color;
		v[0].x = GetPos().x;
		v[0].y = GetPos().y;
		for( int i = 0; i <= SINTABLE_SIZE>>2; i++ )
		{
			y = _offset * _sintable[(i<<1)+(SINTABLE_SIZE>>2) & SINTABLE_MASK];
			x = _offset * _sintable[i<<1];
			v[i+1].x = GetPos().x - x*_lightDirection.x - y*_lightDirection.y;
			v[i+1].y = GetPos().y - x*_lightDirection.y + y*_lightDirection.x;
			v[i+1].color.dwColor = 0x00000000;
		}

		v[(SINTABLE_SIZE>>2)+2].color.dwColor = 0x00000000;
		v[(SINTABLE_SIZE>>2)+2].x = GetPos().x + _radius * _lightDirection.x + _offset*_lightDirection.y;
		v[(SINTABLE_SIZE>>2)+2].y = GetPos().y + _radius * _lightDirection.y - _offset*_lightDirection.x;

		v[(SINTABLE_SIZE>>2)+3].color = color;
		v[(SINTABLE_SIZE>>2)+3].x = GetPos().x + _radius * _lightDirection.x;
		v[(SINTABLE_SIZE>>2)+3].y = GetPos().y + _radius * _lightDirection.y;

		v[(SINTABLE_SIZE>>2)+4].color.dwColor = 0x00000000;
		v[(SINTABLE_SIZE>>2)+4].x = GetPos().x + _radius * _lightDirection.x - _offset*_lightDirection.y;
		v[(SINTABLE_SIZE>>2)+4].y = GetPos().y + _radius * _lightDirection.y + _offset*_lightDirection.x;

		v = g_render->DrawFan((SINTABLE_SIZE>>2)+1);
		v[0].color = color;
		v[0].x = GetPos().x + _radius * _lightDirection.x;
		v[0].y = GetPos().y + _radius * _lightDirection.y;
		for( int i = 0; i <= SINTABLE_SIZE>>2; i++ )
		{
			y = _offset * _sintable[(i<<1)+(SINTABLE_SIZE>>2) & SINTABLE_MASK];
			x = _offset * _sintable[i<<1] + _radius;
			v[i+1].x = GetPos().x + x*_lightDirection.x - y*_lightDirection.y;
			v[i+1].y = GetPos().y + x*_lightDirection.y + y*_lightDirection.x;
			v[i+1].color.dwColor = 0x00000000;
		}
		break;
	default:
		assert(false);
	}

	if( shadows )
		g_render->ShadowsOff();
}

void GC_Light::Kill()
{
	SAFE_KILL(_lampSprite);
	GC_Actor::Kill();
}

void GC_Light::MoveTo(const vec2d &pos)
{
	_lampSprite->MoveTo(pos);
	GC_Actor::MoveTo(pos);
}

void GC_Light::SetTimeout(float t)
{
	assert(t > 0);
	_timeout = t;
	SetEvents(GC_FLAG_OBJECT_EVENTS_TS_FIXED);
}

void GC_Light::TimeStepFixed(float dt)
{
	assert(_timeout > 0);
	_intensity = _intensity * (_timeout - dt) / _timeout;
	_timeout -= dt;
	if( _timeout <= 0 ) Kill();
}

void GC_Light::SetActive(bool activate)
{
	SetFlags(GC_FLAG_LIGHT_ACTIVE, activate);
	_lampSprite->SetVisible(activate);
}

void GC_Light::Update()
{
	if( LIGHT_SPOT == _type )
	{
		_lampSprite->SetTexture("shine");
		_lampSprite->SetZ(g_conf.sv_nightmode.Get() ? Z_PARTICLE : Z_NONE);
	}
}

/////////////////////////////////////////////////////////////

IMPLEMENT_SELF_REGISTRATION(GC_Spotlight)
{
	ED_ITEM( "spotlight", "obj_spotlight", 3 );
	return true;
}

GC_Spotlight::GC_Spotlight(FromFile)
  : GC_2dSprite(FromFile())
{
}

GC_Spotlight::GC_Spotlight(float x, float y)
  : _active(true)
{
	MakeLight();
	MoveTo(vec2d(x, y));
	SetTexture("spotlight");
	SetZ(Z_PROJECTILE);
}

GC_Spotlight::~GC_Spotlight()
{
}

void GC_Spotlight::MakeLight()
{
	_light = WrapRawPtr(new GC_Light(GC_Light::LIGHT_SPOT));
	_light->SetRadius(200);
	_light->SetIntensity(1.0f);
	_light->SetOffset(170);
	_light->SetAspect(0.5f);
	_light->SetLightDirection(GetDirection());
	_light->MoveTo(GetPos() + GetDirection() * 7);
	_light->SetActive(_active);
}

void GC_Spotlight::RestoreEffects()
{
	MakeLight();
}

void GC_Spotlight::Serialize(SaveFile &f)
{
	GC_2dSprite::Serialize(f);
	f.Serialize(_active);
}

void GC_Spotlight::Kill()
{
	SAFE_KILL(_light);
	GC_2dSprite::Kill();
}

void GC_Spotlight::MoveTo(const vec2d &pos)
{
	_light->MoveTo(pos + GetDirection() * 7);
	GC_2dSprite::MoveTo(pos);
}

void GC_Spotlight::EditorAction()
{
	static vec2d delta(PI2 / 16);
	vec2d dir = Vec2dAddDirection(GetDirection(), delta);
	dir.Normalize();
	SetDirection(dir);
	_light->SetLightDirection(dir);
	_light->MoveTo(GetPos() + dir * 7);
}

void GC_Spotlight::MapExchange(MapFile &f)
{
	GC_2dSprite::MapExchange(f);

	float dir = GetDirection().Angle();
	int active = _active;

	MAP_EXCHANGE_INT(active, active, 1);
	MAP_EXCHANGE_FLOAT(dir, dir, 0);

	if( f.loading() )
	{
		SetDirection(vec2d(dir));
		_light->SetLightDirection(GetDirection());
		_light->MoveTo(GetPos() + GetDirection() * 7);
		_active = (0 != active);
		_light->SetActive(_active);
	}
}

PropertySet* GC_Spotlight::NewPropertySet()
{
	return new MyPropertySet(this);
}

GC_Spotlight::MyPropertySet::MyPropertySet(GC_Object *object)
  : BASE(object)
  , _propActive( ObjectProperty::TYPE_INTEGER, "active"  )
{
	_propActive.SetIntRange(0, 1);
}

int GC_Spotlight::MyPropertySet::GetCount() const
{
	return BASE::GetCount() + 1;
}

ObjectProperty* GC_Spotlight::MyPropertySet::GetProperty(int index)
{
	if( index < BASE::GetCount() )
		return BASE::GetProperty(index);

	switch( index - BASE::GetCount() )
	{
	case 0: return &_propActive;
	}

	assert(false);
	return NULL;
}

void GC_Spotlight::MyPropertySet::MyExchange(bool applyToObject)
{
	BASE::MyExchange(applyToObject);

	GC_Spotlight *tmp = static_cast<GC_Spotlight *>(GetObject());

	if( applyToObject )
	{
		tmp->_active = (0 != _propActive.GetIntValue());
		tmp->_light->SetActive(tmp->_active);
	}
	else
	{
		_propActive.SetIntValue(tmp->_active ? 1 : 0);
	}
}

///////////////////////////////////////////////////////////////////////////////
// end of file
