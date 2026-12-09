// Effects.cpp

#include "stdafx.h"
#include "Effects.h"

#include "functions.h"
#include "constants.h"
#include "config/Config.h"

#include "Level.h"
#include "Macros.h"
#include "light.h"
#include "sound.h"
#include "particles.h"
#include "Camera.h"
#include "Player.h"
#include "Vehicle.h"
#include "GameClasses.h"

///////////////////////////////////////////////////////////////////////////////

static void Flash(const vec2d &pos, float radius, float intensity, float timeout)
{
	GC_Light *pLight = new GC_Light(GC_Light::LIGHT_POINT);
	pLight->MoveTo(pos);
	pLight->SetRadius(radius);
	pLight->SetIntensity(intensity);
	pLight->SetTimeout(timeout);
}

// particles flying out of the hit point within the angle norm +- spread
static void Fan(const vec2d &hit, const vec2d &norm, float spread, int count, const TextureCache &tex,
                float speedMin, float speedRand, float lifeMin, float lifeRand)
{
	float a = norm.Angle();
	float a1 = a - spread;
	float a2 = a + spread;
	for( int i = 0; i < count; ++i )
	{
		vec2d dir(a1 + frand(a2 - a1));
		new GC_Particle(hit, dir * (frand(speedRand) + speedMin), tex, frand(lifeRand) + lifeMin, dir);
	}
}

///////////////////////////////////////////////////////////////////////////////

namespace fx
{

void Sound(enumSoundTemplate sound, const vec2d &pos)
{
	PLAY(sound, pos);
}

void SoundAttached(enumSoundTemplate sound, GC_Actor *actor)
{
	new GC_Sound_link(sound, SMODE_PLAY, actor);
}

void CannonSmoke(const vec2d &muzzle, const vec2d &dir)
{
	static const TextureCache tex("particle_smoke");
	new GC_Particle(muzzle + dir * 26.0f, SPEED_SMOKE + dir * 50.0f, tex, frand(0.3f) + 0.2f);
}

void RamJet(const vec2d &pos, const vec2d &dir, const vec2d &velocity)
{
	static const TextureCache tex1("particle_fire2");
	static const TextureCache tex2("particle_yellow");
	static const TextureCache tex3("particle_fire");

	// primary
	{
		const vec2d &a = dir;
		vec2d emitter = pos - a * 20.0f;
		for( int i = 0; i < 29; ++i )
		{
			float time = frand(0.05f) + 0.02f;
			float t = frand(6.0f) - 3.0f;
			vec2d dx(-a.y * t, a.x * t);
			new GC_Particle(emitter + dx, velocity - a * frand(800.0f) - dx / time, fabs(t) > 1.5 ? tex1 : tex2, time);
		}
	}

	// secondary
	for( float l = -1; l < 2; l += 2 )
	{
		vec2d a = Vec2dAddDirection(dir, vec2d(l * 0.15f));
		vec2d emitter = pos - a * 15.0f + vec2d( -a.y, a.x) * l * 17.0f;
		for( int i = 0; i < 10; i++ )
		{
			float time = frand(0.05f) + 0.02f;
			float t = frand(2.5f) - 1.25f;
			vec2d dx(-a.y * t, a.x * t);
			new GC_Particle(emitter + dx, velocity - a * frand(600.0f) - dx / time, tex3, time);
		}
	}
}

void HitSound(const vec2d &hit, int chance)
{
	if( rand() < chance )
		PLAY(SND_Hit1, hit);
	else if( rand() < chance )
		PLAY(SND_Hit3, hit);
	else if( rand() < chance )
		PLAY(SND_Hit5, hit);
}

void FloatingText(const vec2d &pos, const string_t &text, const char *font)
{
	new GC_Text_ToolTip(pos, text, font);
}

void PickupRespawn(const vec2d &pos)
{
	static const TextureCache tex1("particle_1");

	PLAY(SND_puRespawn, pos);
	for( int n = 0; n < 50; ++n )
	{
		vec2d a(PI2 * (float) n / 50);
		new GC_Particle(pos + a * 25, a * 25, tex1, frand(0.5f) + 0.1f);
	}
}

void ShieldHit(const vec2d &pos, const vec2d &hit, const vec2d &velocity)
{
	static const TextureCache tex("particle_3");

	PLAY(rand() % 2 ? SND_InvHit1 : SND_InvHit2, pos);
	vec2d dir = (hit - pos).Normalize();
	vec2d p   = vec2d(dir.y, -dir.x);
	for( int i = 0; i < 7; i++ )
	{
		new GC_Particle(pos + dir * 26.0f + p * (float) (i<<1), velocity, tex, frand(0.4f)+0.1f);
		new GC_Particle(pos + dir * 26.0f - p * (float) (i<<1), velocity, tex, frand(0.4f)+0.1f);
	}
}

void TrackMarks(const vec2d &from, const vec2d &to, float density, float &path)
{
	static const TextureCache track("cat_track");

	vec2d e = to - from;
	float len = e.len();
	e /= len;
	while( path < len )
	{
		GC_Particle *p = new GC_Particle(from + e * path, vec2d(0,0), track, 12, e);
		p->SetZ(Z_WATER);
		p->SetFade(true);
		path += density;
	}
	path -= len;
}

void DamageSmoke(const vec2d &pos)
{
	static const TextureCache smoke("particle_smoke");
	(new GC_Particle(pos + vrand(frand(24.0f)), SPEED_SMOKE, smoke, 1.5f))->_time = frand(1.0f);
}

void DamageShake(const GC_Vehicle *veh, float level)
{
	FOREACH( g_level->GetList(LIST_cameras), GC_Camera, pCamera )
	{
		if( !pCamera->GetPlayer() ) continue;
		if( veh == pCamera->GetPlayer()->GetVehicle() )
		{
			pCamera->Shake(level);
			break;
		}
	}
}

void WallDestroy(const vec2d &pos, float radius, bool smoke)
{
	static const TextureCache tex("particle_smoke");

	PLAY(SND_WallDestroy, pos);

	if( g_conf.g_particles.Get() )
	{
		for( int n = 0; n < 5; ++n )
		{
			(new GC_Brick_Fragment_01(pos + vrand(radius), vec2d(frand(100.0f) - 50, -frand(100.0f))))->SetShadow(true);
		}
		if( smoke )
			new GC_Particle(pos, SPEED_SMOKE, tex, frand(0.2f) + 0.3f);
	}
}

void WallChip(const vec2d &hit, const vec2d &center)
{
	if( !g_conf.g_particles.Get() )
		return;

	vec2d v = hit - center;
	if( fabsf(v.x) > fabsf(v.y) )
	{
		v.x = v.x > 0 ? 50.0f : -50.0f;
		v.y = 0;
	}
	else
	{
		v.x = 0;
		v.y = v.y > 0 ? 50.0f : -50.0f;
	}
	v += vrand(25);

	(new GC_Brick_Fragment_01(hit, v))->SetShadow(true);
}

void TurretSmoke(const vec2d &muzzle, const vec2d &dir)
{
	static const TextureCache tex("particle_smoke");
	new GC_Particle(muzzle, SPEED_SMOKE + dir * 50, tex, frand(0.3f) + 0.2f);
}

void TurretSpark(const vec2d &muzzle, const vec2d &dir)
{
	static const TextureCache tex("particle_1");
	new GC_Particle(muzzle, dir * (400 + frand(400.0f)), tex, frand(0.06f) + 0.03f);
}

void StandardExplosion(const vec2d &pos)
{
	static const TextureCache tex1("particle_1");
	static const TextureCache tex2("particle_smoke");
	static const TextureCache tex3("smallblast");

	if( g_conf.g_particles.Get() )
	{
		for( int n = 0; n < 28; ++n )
		{
			// ring
			float ang = frand(PI2);
			new GC_Particle(pos, vec2d(ang) * 100, tex1, frand(0.5f) + 0.1f);

			// smoke
			ang = frand(PI2);
			float d = frand(64.0f) - 32.0f;
			(new GC_Particle(pos + vec2d(ang) * d, SPEED_SMOKE, tex2, 1.5f))->_time = frand(1.0f);
		}
		GC_Particle *p = new GC_Particle(pos, vec2d(0,0), tex3, 8.0f, vrand(1));
		p->SetZ(Z_WATER);
		p->SetFade(true);
	}

	PLAY(SND_BoomStandard, pos);
}

void BigExplosion(const vec2d &pos)
{
	static const TextureCache tex1("particle_1");
	static const TextureCache tex2("particle_2");
	static const TextureCache tex4("particle_trace");
	static const TextureCache tex5("particle_smoke");
	static const TextureCache tex6("bigblast");

	if( g_conf.g_particles.Get() )
	{
		for( int n = 0; n < 80; ++n )
		{
			// ring
			for( int i = 0; i < 2; ++i )
			{
				new GC_Particle(pos + vrand(frand(20.0f)), vrand((200.0f + frand(30.0f)) * 0.9f), tex1, frand(0.6f) + 0.1f);
			}

			vec2d a;

			// dust
			a = vrand(frand(40.0f));
			new GC_Particle(pos + a, a * 2, tex2, frand(0.5f) + 0.25f);

			// sparkles
			a = vrand(1);
			new GC_Particle(pos + a * frand(40.0f), a * frand(80.0f), tex4, frand(0.3f) + 0.2f, a);

			// smoke
			a = vrand(frand(48.0f));
			(new GC_Particle(pos + a, SPEED_SMOKE + a * 0.5f, tex5, 1.5f))->_time = frand(1.0f);
		}

		GC_Particle *p = new GC_Particle(pos, vec2d(0,0), tex6, 20.0f, vrand(1));
		p->SetZ(Z_WATER);
		p->SetFade(true);
	}

	PLAY(SND_BoomBig, pos);
}

void ExplosionShake(const vec2d &pos, float radius)
{
	FOREACH( g_level->GetList(LIST_cameras), GC_Camera, pCamera )
	{
		if( !pCamera->GetPlayer() ) continue;
		if( pCamera->GetPlayer()->GetVehicle() )
		{
			float level = 0.5f * (radius - (pos - pCamera->GetPlayer()->GetVehicle()->GetPos()).len() * 0.3f) / radius;
			if( level > 0 )
				pCamera->Shake(level);
		}
	}
}

void RocketTrail(const vec2d &pos, const vec2d &dir, float velocity, bool homing)
{
	static TextureCache fire1("particle_fire");
	static TextureCache fire2("particle_fire2");

	new GC_Particle(pos - dir * 8.0f, dir * (velocity * 0.3f), homing ? fire2:fire1, frand(0.1f) + 0.02f);
}

void BulletHit(const vec2d &hit, const vec2d &norm)
{
	static TextureCache tex("particle_trace");
	Fan(hit, norm, 1.4f, 7, tex, 50.0f, 50.0f, 0.03f, 0.1f);
	Flash(hit, 50, 0.5f, 0.3f);
}

void BulletTrail(const vec2d &pos, const vec2d &dir)
{
	static const TextureCache tex("particle_trace2");
	new GC_Particle(pos, vec2d(0,0), tex, frand(0.01f) + 0.09f, dir);
}

void CannonHit(const vec2d &hit, const vec2d &norm)
{
	static TextureCache tex1("particle_trace");
	static TextureCache tex2("explosion_s");

	Fan(hit, norm, 1.4f, 9, tex1, 50.0f, 100.0f, 0.05f, 0.2f);
	Flash(hit, 80, 1.5f, 0.3f);
	new GC_Particle(hit, vec2d(0,0), tex2, 0.3f, vrand(1));
	PLAY(SND_BoomBullet, hit);
}

void CannonTrail(const vec2d &pos, const vec2d &dir, bool advanced)
{
	static TextureCache tex1("particle_trace");
	static TextureCache tex2("particle_trace2");
	new GC_Particle(pos, vec2d(0,0), advanced ? tex1:tex2, frand(0.05f) + 0.05f, dir);
}

void PlazmaHit(const vec2d &hit, const vec2d &norm)
{
	static TextureCache tex1("particle_green");
	static TextureCache tex2("explosion_plazma");

	Fan(hit, norm, 1.5f, 15, tex1, 50.0f, 100.0f, 0.05f, 0.2f);
	Flash(hit, 90, 1.5f, 0.4f);
	new GC_Particle(hit, vec2d(0,0), tex2, 0.3f, vrand(1));
	PLAY(SND_PlazmaHit, hit);
}

void PlazmaTrail(const vec2d &pos)
{
	static TextureCache tex1("particle_green");
	new GC_Particle(pos, vec2d(0,0), tex1, frand(0.15f) + 0.10f);
}

void BfgHit(const vec2d &hit, const vec2d &norm)
{
	static TextureCache tex1("particle_green");
	static TextureCache tex2("explosion_g");

	float a = norm.Angle();
	float a1 = a - 1.4f;
	float a2 = a + 1.4f;
	for( int n = 0; n < 64; n++ )
	{
		// ring
		new GC_Particle(hit, vec2d(a1 + frand(a2 - a1)) * (frand(100.0f) + 50.0f), tex1, frand(0.3f) + 0.15f);
	}

	Flash(hit, WEAP_BFG_RADIUS * 3, 1.5f, 0.5f);
	new GC_Particle(hit, vec2d(0,0), tex2, 0.3f);
	PLAY(SND_BfgFlash, hit);
}

void BfgTrail(const vec2d &pos)
{
	static TextureCache tex("particle_green");
	vec2d dx = vrand(WEAP_BFG_RADIUS) * frand(1.0f);
	new GC_Particle(pos + dx, vrand(7.0f), tex, 0.7f);
}

void FireTrail(const vec2d &pos, const vec2d &dir, float velocity, float radius, float rotation)
{
	static TextureCache tex("projectile_fire");

	if( g_conf.g_particles.Get() )
	{
		GC_Particle *p = new GC_ParticleScaled(pos + vrand(3), dir * (velocity/3) + vrand(10.0f),
			tex, 0.1f + frand(0.3f), vrand(1), radius);
		p->SetFade(true);
		p->SetAutoRotate(rotation);
	}
}

void AutocannonHit(const vec2d &hit, const vec2d &norm, bool concrete)
{
	static const TextureCache tex("particle_trace");

	if( concrete )
	{
		switch( rand() % 2 )
		{
		case 0:
			PLAY(SND_AC_Hit2, hit);
			break;
		case 1:
			PLAY(SND_AC_Hit3, hit);
			break;
		}
	}
	else
	{
		PLAY(SND_AC_Hit1, hit);
	}

	float a = norm.Angle();
	float a1 = a - 1.0f;
	float a2 = a + 1.0f;
	for( int i = 0; i < 12; i++ )
	{
		vec2d dir(a1 + frand(a2 - a1));
		new GC_Particle(hit, dir * frand(300.0f), tex, frand(0.05f) + 0.05f, dir);
	}

	Flash(hit + norm * 5.0f, 80, 1.5f, 0.1f);
}

void AutocannonTrail(const vec2d &pos, const vec2d &dir)
{
	static const TextureCache tex("particle_trace2");
	new GC_Particle(pos, vec2d(0,0), tex, frand(0.05f) + 0.05f, dir);
}

void GaussTrail(const vec2d &pos, const vec2d &dir, bool advanced)
{
	static const TextureCache tex1("particle_gauss1");
	static const TextureCache tex2("particle_gauss2");

	GC_Particle *p = new GC_Particle(pos, vec2d(0,0), advanced ? tex2 : tex1, 0.2f, dir);
	p->SetZ(Z_GAUSS_RAY);
	p->SetFade(true);
}

void GaussHit(const vec2d &hit, const vec2d &norm)
{
	static const TextureCache tex("particle_gausshit");
	(new GC_Particle(hit, vec2d(0,0), tex, 0.5f, vec2d(norm.y, -norm.x)))->SetFade(true);
}

void DiskSparks(const vec2d &hit, const vec2d &norm)
{
	static const TextureCache tex1("particle_trace");
	for( int i = 0; i < 11; ++i )
	{
		vec2d v = (norm + vrand(frand(1.0f))) * 100.0f;
		vec2d vnorm = v;
		vnorm.Normalize();
		new GC_Particle(hit, v, tex1, frand(0.2f) + 0.02f, vnorm);
	}
}

void DiskBounce(const vec2d &hit, const vec2d &norm)
{
	Flash(hit + norm * 5.0f, 70, 1.5f, 0.1f);
}

void DiskBurst(const vec2d &hit)
{
	static const TextureCache tex2("explosion_e");
	new GC_Particle(hit, vec2d(0,0), tex2, 0.2f, vrand(1));
	Flash(hit, 100, 1.5f, 0.2f);
	PLAY(SND_BoomBullet, hit);
}

void DiskTrail(const vec2d &pos, const vec2d &dir)
{
	static const TextureCache tex("particle_trace2");

	vec2d dx = vrand(3.0f);
	float time = frand(0.01f) + 0.03f;

	vec2d v = (-dx - dir * (-dx * dir)) / time;
	vec2d d(v - dir * (32.0f / time));
	d.Normalize();
	new GC_Particle(pos + dx - dir * 4.0f, v, tex, time, d);
}

} // namespace fx

///////////////////////////////////////////////////////////////////////////////
// end of file
