// Effects.h
//
// What the players see and hear when something happens in the game world.
//
// The game logic reports an event here and never looks at the result. Effects use their own
// random numbers (frand, vrand, rand - never net_rand) and the particles are not saved in
// snapshots (GC_Object::IsEffect), so this code may change freely without changing the game:
// game\tests\net-tests.ps1 -Tests golden proves that. A server that sent the world state
// instead of the players' input would send these events to the clients.
//
// Effects that belong to a game object for its whole life (the light of a projectile, the
// engine sound of a tank) still live in that object.

#pragma once

class GC_Actor;
class GC_Vehicle;

namespace fx
{
	void Sound(enumSoundTemplate sound, const vec2d &pos);
	void SoundAttached(enumSoundTemplate sound, GC_Actor *actor); // follows the actor, plays once

	// weapons
	void AimMarker(const vec2d &pos, const vec2d &dir, bool compact = false);
	void HeadingGlow(const vec2d &tip, const vec2d &forward);
	void RoundTracer(const vec2d &pos, const vec2d &dir, float length, float width);
	void CannonSmoke(const vec2d &muzzle, const vec2d &dir); // after a shot
	void RamJet(const vec2d &pos, const vec2d &dir, const vec2d &velocity); // every frame while it pushes

	void HitSound(const vec2d &hit, int chance); // a ricochet off armour, sometimes (chance of rand())
	void FloatingText(const vec2d &pos, const string_t &text, const char *font); // a score, a nick

	// pickups
	void PickupRespawn(const vec2d &pos);
	void ShieldHit(const vec2d &pos, const vec2d &hit, const vec2d &velocity);

	// vehicles
	void TrackMarks(const vec2d &from, const vec2d &to, float density, float &path); // path: the distance left from the last mark
	void DamageSmoke(const vec2d &pos);
	void DamageShake(const GC_Vehicle *veh, float level); // the camera of the player who drives it

	// walls, crates and turrets
	void WallDestroy(const vec2d &pos, float radius, bool smoke);
	void WallChip(const vec2d &hit, const vec2d &center); // a brick piece flies off the side that was hit
	void TurretSmoke(const vec2d &muzzle, const vec2d &dir);
	void TurretSpark(const vec2d &muzzle, const vec2d &dir);

	// explosions; the damage and the light are the explosion object's
	void StandardExplosion(const vec2d &pos);
	void BigExplosion(const vec2d &pos);
	void ExplosionShake(const vec2d &pos, float radius); // the cameras of the players near it

	// projectiles; the hits are only the look and the sound, the damage is the projectile's
	void RocketTrail(const vec2d &pos, const vec2d &dir, float velocity, bool homing);
	void BulletHit(const vec2d &hit, const vec2d &norm);
	void BulletTrail(const vec2d &pos, const vec2d &dir);
	void CannonHit(const vec2d &hit, const vec2d &norm); // the advanced shell makes a real explosion instead
	void CannonTrail(const vec2d &pos, const vec2d &dir, bool advanced);
	void PlazmaHit(const vec2d &hit, const vec2d &norm);
	void PlazmaTrail(const vec2d &pos);
	void BfgHit(const vec2d &hit, const vec2d &norm);
	void BfgTrail(const vec2d &pos);
	void FireTrail(const vec2d &pos, const vec2d &dir, float velocity, float radius, float rotation);
	void AutocannonHit(const vec2d &hit, const vec2d &norm, bool concrete);
	void AutocannonTrail(const vec2d &pos, const vec2d &dir);
	void GaussTrail(const vec2d &pos, const vec2d &dir, bool advanced);
	void GaussHit(const vec2d &hit, const vec2d &norm);
	void DiskSparks(const vec2d &hit, const vec2d &norm); // every bounce
	void DiskBounce(const vec2d &hit, const vec2d &norm);
	void DiskBurst(const vec2d &hit);                     // the last bounce; the shrapnel is real
	void DrawDisk(const vec2d &pos);
	void DiskTrail(const vec2d &pos, const vec2d &dir);
}

///////////////////////////////////////////////////////////////////////////////
// end of file
