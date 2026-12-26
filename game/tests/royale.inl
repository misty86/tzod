#include "gc/Vehicle.h"
#include "gc/Weapons.h"
#include "gc/projectiles.h"
#include "gc/crate.h"
#include "gc/particles.h"
#include "gc/Camera.h"

// Visual regression sheet. Use identical horizontal shots in each column.
static int CheckFlightVisuals(GC_Vehicle *tank)
{
	const vec2d p(175*CELL_SIZE,175*CELL_SIZE), v(1200,0);
	tank->MoveTo(p);
	tank->GetVisual()->SyncWithParent();
	auto owner = tank->GetOwner();
	const int w=g_render->GetWidth(), h=g_render->GetHeight();
	if (w<1000 || h<650) return 90;
	const int col=(w-168)/4, row=h/10;
	auto font = g_texman->FindSprite("font_default");
	g_render->SetAmbient(1);
	g_render->Begin();
	g_render->SetMode(RM_INTERFACE);
	for (int c=0;c<4;++c)
	{
		const auto &t = g_texman->Get(g_texman->FindSprite(Level::battleRegions[c].ground));
		const float x=168+c*col, u=col/t.pxFrameWidth, r=h/t.pxFrameHeight;
		auto *q=g_render->DrawQuad(t.dev_texture);
		q[0]={x,0,0,0xffffffff,0,0};
		q[1]={x+col,0,0,0xffffffff,u,0};
		q[2]={x+col,float(h),0,0xffffffff,u,r};
		q[3]={x,float(h),0,0xffffffff,0,r};
	}
	const char *labels[]={"Прицел","Ракеты","Пулемёт","Пушка","Плазма","BFG","Огнемёт","Автопушка","Риппер","Гаусс"};
	for (int i=0;i<10;++i)
		g_texman->DrawBitmapText(16,(i+0.5f)*row,font,0xffffffff,labels[i],alignTextLC);
	for (int c=0;c<4;++c)
	{
		const vec2d center(168+(c+0.5f)*col,row/2.f);
		fx::HeadingGlow(center-vec2d(44,0),vec2d(1,0));
		fx::AimMarker(center,vec2d(1,0));
		fx::AimMarker(center+vec2d(48,-8),vec2d(-0.2f),true);
		fx::AimMarker(center+vec2d(48, 8),vec2d( 0.2f),true);
	}
	g_level->_time = 64;
	GC_Projectile *shots[] = {
		new GC_Rocket(p,v,tank,owner,false),new GC_Bullet(p,v,tank,owner,false),
		new GC_TankBullet(p,v,tank,owner,false),new GC_PlazmaClod(p,v,tank,owner,false),
		new GC_BfgCore(p,v,tank,owner,false),new GC_FireSpark(p,v,tank,owner,false),
		new GC_ACBullet(p,v,tank,owner,false),new GC_Disk(p,v,tank,owner,false),
		new GC_GaussRay(p,v,tank,owner,false)
	};
	for (int i=0;i<9;++i)
	{
		auto *shot=shots[i];
		for (int step=0;step<9;++step)
		{
			FOREACH_SAFE(g_level->ts_floating,GC_Object,obj)
				if (auto *part=dynamic_cast<GC_Particle*>(obj)) part->TimeStepFloat(1.f/60);
			shot->TimeStepFixed(1.f/60);
		}
		for (int c=0;c<4;++c)
		{
			RECT box={168+c*col,(i+1)*row,168+(c+1)*col,(i+2)*row};
			g_render->Camera(&box,shot->GetPos().x-col*0.72f,shot->GetPos().y-row*0.5f,1,0);
			g_render->SetMode(RM_WORLD);
			for (int z=0;z<Z_COUNT;++z)
			{
				if (z==Z_PROJECTILE && shot->GetVisible() && shot->GetZ()==Z_PROJECTILE) shot->Draw();
				FOREACH(g_level->ts_floating,GC_Object,obj)
					if (auto *part=dynamic_cast<GC_Particle*>(obj))
						if (part->GetZ()==z) part->Draw();
			}
		}
		FOREACH_SAFE(g_level->ts_floating,GC_Object,obj)
			if (auto *part=dynamic_cast<GC_Particle*>(obj)) static_cast<GC_Object*>(part)->Kill();
		shot->Kill();
	}
	g_render->SetMode(RM_INTERFACE);
	char file[] = "flight.tga";
	if (!g_render->TakeScreenshot(file)) return 91;
	g_render->End();
	// One full glow cycle with the rotating cursor and heading arrow.
	if (w>=1280 && h>=720)
	{
		g_render->Begin();
		g_render->SetMode(RM_INTERFACE);
		const auto &t = g_texman->Get(g_texman->FindSprite(Level::battleRegions[0].ground));
		for (int i=0; i<120; ++i)
		{
			const float x = float((i%8)*160), y = float((i/8)*48);
			const float u = 160/t.pxFrameWidth, v = 48/t.pxFrameHeight;
			auto *q = g_render->DrawQuad(t.dev_texture);
			q[0]={x,y,0,0xffffffff,0,0};
			q[1]={x+160,y,0,0xffffffff,u,0};
			q[2]={x+160,y+48,0,0xffffffff,u,v};
			q[3]={x,y+48,0,0xffffffff,0,v};
			g_level->_time = i/40.f;
			fx::HeadingGlow(vec2d(x+32,y+24),vec2d(1,0));
			fx::AimMarker(vec2d(x+80,y+24),vec2d(g_level->_time*5));
			fx::AimMarker(vec2d(x+130,y+16),vec2d(-0.2f),true);
			fx::AimMarker(vec2d(x+130,y+32),vec2d(0.2f),true);
		}
		g_render->SetMode(RM_INTERFACE);
		char glow[] = "glow.tga";
		if (!g_render->TakeScreenshot(glow)) return 92;
		g_render->End();
	}
	// Show the real inventory with distinguishable ammo counts and an active slot.
	g_level->_time = 64;
	(new GC_Weap_Minigun(p.x,p.y))->Attach(tank);
	for (int i=0; i<GC_Vehicle::AmmoTypes; ++i) tank->battleAmmo[i]=GC_Vehicle::AmmoPack(i);
	(new GC_Weap_Minigun(p.x,p.y))->Attach(tank);
	if (tank->battleAmmo[8] != 2*GC_Vehicle::AmmoPack(8)) return 151;
	// The test starts a match directly, bypassing normal menu dismissal.
	auto *desktop = g_gui->GetDesktop();
	for (auto *child = desktop->GetFirstChild(); child; child = child->GetNextSibling())
		if (child->Contains(g_gui->GetFocusWnd())) child->SetVisible(false);
	desktop->SetDrawBackground(false);
	g_render->Begin();
	g_gui->Render();
	g_render->SetMode(RM_INTERFACE);
	fx::AimMarker(vec2d(w/2.f+96,h/2.f),vec2d(1,0));
	char hud[] = "royale-inventory.tga";
	if (!g_render->TakeScreenshot(hud)) return 93;
	g_render->End();
	for (int left : {10, 0})
	{
		g_level->_time = Level::DropTimes[0]-left;
		g_level->UpdateAirDrops(g_level->BattleArea());
		g_render->Begin();
		g_gui->Render();
		g_render->SetMode(RM_INTERFACE); // flush the final text batch before readback
		char fileName[48];
		sprintf_s(fileName,"royale-drop-%d.tga",left);
		if (!g_render->TakeScreenshot(fileName)) return 94;
		g_render->End();
	}
	GC_Camera *cam = nullptr;
	FOREACH(g_level->GetList(LIST_cameras), GC_Camera, c)
		if (!c->IsKilled() && GetRawPtr(c->GetPlayer()) == owner) { cam=c; break; }
	if (!cam) return 152;
	const auto winter = g_level->BattleBounds(Level::battleRegions[2]);
	const vec2d snow(winter.left+70*CELL_SIZE, winter.top+70*CELL_SIZE);
	tank->MoveTo(snow);
	tank->GetVisual()->SyncWithParent();
	for (int i=0; i<160; ++i) cam->TimeStepFloat(1.f/60);
	g_render->Begin();
	g_gui->Render();
	g_render->SetMode(RM_INTERFACE);
	char ground[] = "winter.tga";
	if (!g_render->TakeScreenshot(ground)) return 153;
	g_render->End();
	tank->TakeDamage(100000,snow,nullptr);
	cam->TimeStepFloat(1.f/60);
	auto *watched = cam->GetSpectatedPlayer();
	if (!watched || watched == owner) return 154;
	auto *target = watched->GetVehicle();
	(new GC_Weap_BFG(target->GetPos().x,target->GetPos().y))->Attach(target);
	target->SetHealth(137,200);
	target->battleArmor = 2;
	target->battleSpeed = 1;
	watched->battleResult.kills = 3;
	watched->battleResult.damage = 452;
	g_render->Begin();
	g_gui->Render();
	g_render->SetMode(RM_INTERFACE);
	char watch[] = "spectator.tga";
	if (!g_render->TakeScreenshot(watch)) return 155;
	g_render->End();
	if (!cam->CycleSpectatedPlayer() || !cam->GetSpectatedPlayer() ||
		cam->GetSpectatedPlayer() == watched) return 156;
	Sleep(300);
	TRACE("ROYALE_VISUAL_OK");
	return 0;
}

// An unarmed bot should take the clear road around a stack, even if the
// crates move into its path after the bot has chosen the pickup.
static int CheckRoyaleCrates(GC_Player *player, int seed)
{
	const vec2d center(175 * CELL_SIZE, 175 * CELL_SIZE);
	auto *tank = player->GetVehicle();
	tank->MoveTo(center - vec2d(6 * CELL_SIZE, 0));
	tank->SetDirection(vec2d(1,0));
	tank->GetVisual()->SyncWithParent();
	FOREACH_SAFE(g_level->GetList(LIST_pickups), GC_Pickup, p)
		if (!p->GetCarrier() && (p->GetPos()-center).len() < 18*CELL_SIZE) static_cast<GC_Object*>(p)->Kill();
	auto *gun = new GC_Weap_Cannon(center.x + 5*CELL_SIZE, center.y);
	gun->DisableRespawn();
	const bool moved = seed % 2 == 0;
	const int rows = seed % 4 < 2 ? 2 : 4;
	std::vector<SafePtr<GC_RigidBodyDynamic>> crates;
	std::vector<vec2d> positions;
	for (int x : {-16,16})
		for (int y = 16-rows*16; y < rows*16; y += 32)
		{
			const vec2d p = center + vec2d(float(x),float(y));
			positions.push_back(p);
			crates.push_back(WrapRawPtr(new GC_Crate(p.x, p.y + (moved ? 8*CELL_SIZE : 0))));
		}
	float detour = 0, push = 0;
	for (int i = 0; i < 480 && !tank->GetWeapon(); ++i)
	{
		if (moved && i == 20)
			for (size_t j = 0; j < crates.size(); ++j) crates[j]->MoveTo(positions[j]);
		g_level->Step(ControlPacketVector(), 1.0f/60);
		detour = std::max(detour, fabsf(tank->GetPos().y - center.y));
		if (!moved || i >= 20)
			for (size_t j = 0; j < crates.size(); ++j)
			{
				if (!crates[j]) return 40;
				push = std::max(push, (crates[j]->GetPos()-positions[j]).len());
			}
	}
	TRACE("CRATE_TEST rows=%d moved=%d time=%.2f detour=%.1f push=%.1f picked=%d",
		rows, moved, g_level->_time, detour, push, tank->GetWeapon() == gun);
	if (tank->GetWeapon() != gun || detour < rows*16 || push > 1) return 41;
	auto &node = g_level->_field(175,175);
	if (node._crateCount != 4 || g_level->_field(175,183)._crateCount) return 42;
	for (auto &crate : crates) static_cast<GC_Object*>(GetRawPtr(crate))->Kill();
	if (node._crateCount) return 43;
	TRACE("ROYALE_CRATES_OK");
	return 0;
}

// Check the common flight limiter on a clear road, independently of homing
// and drag. Start at the muzzle but measure range from the hull centre.
static int CheckRoyaleRange(GC_Vehicle *tank, GC_Vehicle *target)
{
	const vec2d p(175*CELL_SIZE,175*CELL_SIZE);
	tank->MoveTo(p);
	tank->SetDirection(vec2d(1,0));
	tank->GetVisual()->SyncWithParent();
	g_level->_time = 60;
	auto check = [&](GC_Weapon *weapon, GC_Projectile *projectile, float cells)
	{
		AIWEAPSETTINGS ai = {};
		weapon->SetupAI(&ai);
		const float range = cells * CELL_SIZE;
		if (ai.fAttackRadius_max != range) return false;
		SafePtr<GC_Projectile> shot(projectile);
		const float muzzle = (shot->GetPos()-p).len();
		shot->GC_Projectile::TimeStepFixed((range-muzzle-1)/1024);
		if (shot->IsKilled()) return false;
		shot->GC_Projectile::TimeStepFixed(2.0f/1024);
		return shot->IsKilled() && fabsf((shot->GetPos()-p).len()-range) < 0.1f;
	};
	const vec2d m = p + vec2d(16,0), v(1024,0);
	auto *owner = tank->GetOwner();
	if (!check(new GC_Weap_RocketLauncher(p.x,p.y),new GC_Rocket(m,v,tank,owner,false),36)) return 70;
	if (!check(new GC_Weap_AutoCannon(p.x,p.y),new GC_ACBullet(m,v,tank,owner,false),20)) return 71;
	if (!check(new GC_Weap_Cannon(p.x,p.y),new GC_TankBullet(m,v,tank,owner,false),45)) return 72;
	if (!check(new GC_Weap_Plazma(p.x,p.y),new GC_PlazmaClod(m,v,tank,owner,false),24)) return 73;
	if (!check(new GC_Weap_BFG(p.x,p.y),new GC_BfgCore(m,v,tank,owner,false),35)) return 74;
	if (!check(new GC_Weap_Ripper(p.x,p.y),new GC_Disk(m,v,tank,owner,false),44)) return 75;
	if (!check(new GC_Weap_Minigun(p.x,p.y),new GC_Bullet(m,v,tank,owner,false),16)) return 76;
	auto *flamer = new GC_Weap_Zippo(p.x,p.y);
	if (!check(flamer,new GC_FireSpark(m,v,tank,owner,false),12)) return 77;
	AIWEAPSETTINGS ai = {};
	auto *gauss = new GC_Weap_Gauss(p.x,p.y);
	gauss->SetupAI(&ai);
	SafePtr<GC_GaussRay> ray(new GC_GaussRay(m,v,tank,owner,false));
	ray->TimeStepFixed(1.5f);
	if (ai.fAttackRadius_max != FLT_MAX || ray->IsKilled()) return 78;
	ray->Kill();

	// With drag enabled a full stream must still damage a target at the new limit.
	flamer->SetupAI(&ai);
	target->MoveTo(p+vec2d(ai.fAttackRadius_max,0));
	const float hp = target->GetHealth();
	SafePtr<GC_FireSpark> spark(new GC_FireSpark(p+vec2d(18,0),vec2d(ai.fProjectileSpeed,0),tank,owner,false));
	spark->SetLifeTime(WEAP_ZIPPO_TIME_RELAX * bal::zippo_length);
	for (int i=0; i<65 && !spark->IsKilled(); ++i) spark->TimeStepFixed(1.0f/60);
	if (target->GetHealth() >= hp) return 79;

	auto *ram = new GC_Weap_Ram(p.x,p.y);
	ram->Attach(tank);
	const float before = target->GetHealth();
	target->SetDirection(vec2d(1,0));
	for (int d : {80,65})
	{
		target->MoveTo(p-vec2d(20+target->GetHalfLength()+d,0));
		ram->Fire();
		ram->TimeStepFixed(1.0f/60);
		if ((target->GetHealth() < before) != (d < 75)) return 80;
	}
	TRACE("ROYALE_RANGE_OK");
	return 0;
}

// Fire through a row of breakables in one tick. Neither piercing nor the
// passive field may hit the shooter, and concrete must still stop the orb.
static int CheckRoyaleCombat(GC_Vehicle *tank, GC_Vehicle *other)
{
	g_level->_time = 60;
	const vec2d p(175*CELL_SIZE+16,175*CELL_SIZE+16);
	auto *owner = tank->GetOwner();
	const float expected = DAMAGE_BFGCORE*1.15f;
	tank->MoveTo(p);
	tank->SetDirection(vec2d(1,0));
	other->SetDirection(vec2d(1,0));
	other->_lv.Zero();
	other->MoveTo(p+vec2d(16,100));
	const float hp = tank->GetHealth(), targetHP = other->GetHealth();
	const vec2d muzzle = p+vec2d(16,0), speed(SPEED_BFGCORE,0);
	SafePtr<GC_BfgCore> field(new GC_BfgCore(muzzle,speed,tank,owner,false));
	field->TimeStepFixed(1.f/60);
	const float tick = 0.5f*(1-100.f/WEAP_BFG_RADIUS)*expected/60;
	if (tank->GetHealth()!=hp || fabsf(targetHP-other->GetHealth()-tick)>0.001f) return 101;
	field->Kill();

	other->MoveTo(p+vec2d(288,0));
	SafePtr<GC_Crate> box(new GC_Crate(p.x+64,p.y));
	SafePtr<GC_Wall> brick(new GC_Wall(p.x+112,p.y));
	brick->SetHealth(500,500);
	SafePtr<GC_Crate> box2(new GC_Crate(p.x+160,p.y));
	SafePtr<GC_BfgCore> orb(new GC_BfgCore(muzzle,speed,tank,owner,false));
	orb->TimeStepFixed(0.65f);
	if (!box->IsKilled() || !brick->IsKilled() || !box2->IsKilled() || !orb->IsKilled()) return 102;
	if (tank->GetHealth()!=hp || fabsf(targetHP-other->GetHealth()-tick-expected)>0.002f) return 103;

	SafePtr<GC_Wall_Concrete> stop(new GC_Wall_Concrete(p.x+96,p.y));
	SafePtr<GC_Crate> behind(new GC_Crate(p.x+160,p.y));
	const float before = other->GetHealth();
	SafePtr<GC_BfgCore> blocked(new GC_BfgCore(muzzle,speed,tank,owner,true));
	blocked->TimeStepFixed(0.65f);
	if (!blocked->IsKilled() || stop->IsKilled() || behind->IsKilled() || other->GetHealth()!=before) return 104;
	stop->Kill();
	behind->Kill();
	other->MoveTo(p+vec2d(0,320));
	SafePtr<GC_BfgCore> back(new GC_BfgCore(p+vec2d(64,0),-speed,nullptr,owner,false));
	back->TimeStepFixed(0.25f);
	if (back->IsKilled() || tank->GetHealth()!=hp) return 105;
	back->Kill();

	// Six full-depth hits exhaust a normal 78-damage beam (15 lost per hit).
	for (int i=0; i<7; ++i)
		(new GC_Wall(p.x+64+40*i,p.y))->SetHealth(500,500);
	SafePtr<GC_GaussRay> beam(new GC_GaussRay(muzzle,vec2d(10000,0),tank,owner,false));
	beam->TimeStepFixed(0.01f);
	beam->TimeStepFixed(0.03f);
	if (!beam->IsKilled() || owner->gaussTrace.size()!=2 || !other->GetOwner()->gaussTrace.empty()) return 106;
	const auto &a = owner->gaussTrace.front(), &b = owner->gaussTrace.back();
	if (a.start!=muzzle || a.end!=b.start || b.end!=beam->GetPos() || fabsf(b.end.x-p.x-248)>0.1f) return 107;
	TRACE("ROYALE_COMBAT_OK direct=%.3f field=%.4f gauss=%.1f",expected,tick,b.end.x-p.x);
	// Compare two cameras on the same side of an opaque wall.
	other->MoveTo(p+vec2d(-64,0));
	tank->GetVisual()->SyncWithParent();
	other->GetVisual()->SyncWithParent();
	new GC_Camera(WrapRawPtr(owner));
	new GC_Camera(WrapRawPtr(other->GetOwner()));
	g_render->SetAmbient(1);
	g_render->Begin();
	g_worldView->Render(*g_level);
	g_render->SetMode(RM_INTERFACE);
	char file[] = "gauss-view.tga";
	if (!g_render->TakeScreenshot(file)) return 109;
	g_render->End();
	Sleep(300);
	g_level->_time += 0.4f;
	owner->GC_Player::TimeStepFixed(1.f/60);
	if (!owner->gaussTrace.empty()) return 110;
	return 0;
}

// Hold forward at 60 Hz. Reset position, but not velocity, to keep the
// acceleration run on clear ground, independent of the random map layout.
static int CheckRoyaleSpeed(GC_Vehicle *tank, GC_Vehicle *heavy)
{
	g_level->_time = 60;
	heavy->GetOwner()->SetClass("heavy");
	heavy->ResetClass();
	for (auto *v : {tank,heavy})
	{
		const vec2d p(175*CELL_SIZE+16,175*CELL_SIZE+16);
		// Compare actual rotation to the unmodified class in both directions.
		for (bool left : {false,true})
		{
			auto turnAngle = [&](bool original) {
				v->ResetClass();
				if (original)
				{
					v->_maxRotSpeed = v==tank ? bal::default_max_speed_rot : bal::heavy_max_speed_rot;
					v->_rotatePower = v==tank ? bal::default_power_rot : bal::heavy_power_rot;
					v->_Nw = v==tank ? bal::default_dry_fric_rot : bal::heavy_dry_fric_rot;
				}
				v->MoveTo(p);
				v->SetDirection(vec2d(1,0));
				v->_av = 0;
				VehicleState state = {};
				state._bState_RotateLeft = left;
				state._bState_RotateRight = !left;
				v->SetState(state);
				float angle = 0;
				for (int i=0; i<180; ++i)
				{
					const auto before = v->GetDirection();
					v->TimeStepFixed(1.f/60);
					GC_RigidBodyDynamic::ProcessResponse(1.f/60);
					angle += atan2f(Vec2dCross(before,v->GetDirection()),Vec2dDot(before,v->GetDirection()));
				}
				v->SetState(VehicleState{});
				v->TimeStepFixed(1.f/60);
				GC_RigidBodyDynamic::ProcessResponse(1.f/60);
				v->_av = 0;
				return angle;
			};
			const float oldAngle = turnAngle(true);
			const float newAngle = turnAngle(false);
			TRACE("TURN %s left=%d old=%.4f new=%.4f",v->GetOwner()->GetClass().c_str(),left,oldAngle,newAngle);
			if (fabsf(oldAngle)<1 || fabsf(newAngle/oldAngle-1.15f)>0.001f) return 147;
		}
		v->SetDirection(vec2d(1,0));
		v->MoveTo(p);
		v->GetVisual()->SyncWithParent();
		GC_Weapon *guns[] = {nullptr, new GC_Weap_RocketLauncher(p.x,p.y), new GC_Weap_AutoCannon(p.x,p.y),
			new GC_Weap_Cannon(p.x,p.y), new GC_Weap_Plazma(p.x,p.y), new GC_Weap_Gauss(p.x,p.y),
			new GC_Weap_Ram(p.x,p.y), new GC_Weap_BFG(p.x,p.y), new GC_Weap_Ripper(p.x,p.y),
			new GC_Weap_Minigun(p.x,p.y), new GC_Weap_Zippo(p.x,p.y)};
		for (auto *gun : guns)
		{
			if (gun) gun->Attach(v);
			VehicleState state = {};
			state._bState_MoveForward = true;
			v->SetState(state);
			const float dt = 1.f/60;
			for (int n=0; n<360; ++n)
			{
				v->MoveTo(p);
				v->TimeStepFixed(dt);
				GC_RigidBodyDynamic::ProcessResponse(dt);
			}
			const float expected = (v->_enginePower*v->_inv_m-v->_Nx)*dt/expm1f(v->_Mx*dt);
			TRACE("CRUISE %s %s %.3f px/s %.3f cells/s",v->GetOwner()->GetClass().c_str(),
				gun ? GC_Vehicle::AmmoName(GC_Vehicle::AmmoIndex(gun)) : "None",v->_lv.x,v->_lv.x/CELL_SIZE);
			if (fabsf(v->_lv.x-expected)>0.01f) return 108;
			// Compare actual movement to the balance sheet independently of engine power.
			static constexpr float standardSpeeds[] = {9,6.2f,9,6.1f,8,7,9.5f,5.5f,8.5f,12.88f,10.2f};
			static constexpr float heavySpeeds[] = {6.93f,5.02f,6.93f,6.93f,6.93f,6.93f,6.93f,6.93f,6.93f,12.87f,6.93f};
			const int slot = 1 + GC_Vehicle::AmmoIndex(gun);
			const float target = (v == tank ? standardSpeeds : heavySpeeds)[slot];
			if (fabsf(v->_lv.x/CELL_SIZE - target) >= 0.005f) return 109;
			if (v == tank && fabsf(v->GetMaxSpeed()/CELL_SIZE - target) >= 0.005f) return 110;
			if (auto *ram=dynamic_cast<GC_Weap_Ram*>(gun))
			{
				ram->ProcessRotate(dt);
				state._bState_Fire = true;
				v->SetState(state);
				for (int n=0; n<180; ++n)
				{
					v->MoveTo(p);
					v->TimeStepFixed(dt);
					ram->TimeStepFixed(dt);
					GC_RigidBodyDynamic::ProcessResponse(dt);
				}
				TRACE("CRUISE %s Boost %.3f px/s %.3f cells/s",v->GetOwner()->GetClass().c_str(),v->_lv.x,v->_lv.x/CELL_SIZE);
				if (fabsf(v->_lv.x/CELL_SIZE - (v == tank ? 18.78f : 13.23f)) >= 0.005f) return 111;
			}
		}
		v->GetWeapon()->Detach();
		if (v == tank && fabsf(v->GetMaxSpeed()/CELL_SIZE - 9.0f) >= 0.005f) return 112;
		v->MoveTo(p+vec2d(0,256));
	}
	const auto winter = g_level->BattleBounds(Level::battleRegions[2]);
	bool found[3] = {};
	for (int y=14; y<160; ++y)
		for (int x=14; x<160; ++x)
		{
			const vec2d pos(winter.left+x*CELL_SIZE, winter.top+y*CELL_SIZE);
			const float depth = g_level->SnowDepth(pos);
			if (depth < 0 || depth > 1) return 157;
			const int sample = depth == 0 ? 0 : depth == 1 ? 2 : 1;
			if (found[sample] || (sample == 1 && fabsf(depth-0.5f)>0.02f)) continue;
			tank->MoveTo(pos);
			tank->_lv = vec2d(300,0);
			tank->GC_RigidBodyDynamic::TimeStepFixed(1.f/60);
			const float distance = tank->GetPos().x-pos.x;
			TRACE("SNOW depth %.3f travel %.3f",depth,distance);
			if (fabsf(distance - 5*(1-0.5f*depth)) > 0.001f) return 158;
			GC_RigidBodyDynamic::ProcessResponse(1.f/60);
			found[sample] = true;
		}
	if (!found[0] || !found[1] || !found[2]) return 159;
	TRACE("ROYALE_SPEED_OK");
	return 0;
}

// Check real contact impulses from the first second, not just the damage filter.
static int CheckRoyaleCollisions(GC_Vehicle *tank, GC_Vehicle *other)
{
	g_level->_time = 0;
	const vec2d p(175*CELL_SIZE+16,175*CELL_SIZE+16);
	constexpr float dt = 1.0f/60;
	auto hit = [&](GC_RigidBodyStatic *object, float speed = 1200, float expectedDamage = 0, bool crateFirst = false)
	{
		SafePtr<GC_RigidBodyStatic> hold(object);
		const float hp = tank->GetHealth(), otherHp = object->GetHealth();
		tank->SetDirection(vec2d(1,0));
		tank->MoveTo(object->GetPos()-vec2d(tank->GetHalfLength()+object->GetHalfLength()+speed*dt*0.6f,0));
		tank->_av = 0;
		tank->_lv = vec2d(speed,0);
		tank->GetVisual()->SyncWithParent();
		if (crateFirst)
		{
			// A moving crate can register the contact before the vehicle does.
			tank->MoveTo(tank->GetPos()+vec2d(speed*dt,0));
			tank->_lv.x = (speed-tank->_Nx*dt)*expf(-tank->_Mx*dt);
			static_cast<GC_Crate*>(object)->TimeStepFixed(dt);
		}
		else tank->GC_RigidBodyDynamic::TimeStepFixed(dt);
		const float before = tank->_lv.x;
		GC_RigidBodyDynamic::ProcessResponse(dt);
		if (tank->_lv.x >= before) return false;
		if (object == other)
			return other->GetHealth() < otherHp && (tank->GetWeapon() ? tank->GetHealth()==hp : tank->GetHealth()<hp);
		if (tank->GetHealth()!=hp) return false;
		if (expectedDamage < 0) return object->IsKilled();
		TRACE("OBSTACLE speed=%.2f damage=%.3f expected=%.3f",speed/CELL_SIZE,otherHp-object->GetHealth(),expectedDamage);
		return !object->IsKilled() && fabsf(otherHp-object->GetHealth()-expectedDamage)<0.02f;
	};
	other->SetDirection(vec2d(1,0));
	other->MoveTo(p);
	other->GetVisual()->SyncWithParent();
	other->SetHealth(100000,100000);
	if (!hit(other) || other->_lv.x <= 0) return 81;
	auto *crate = new GC_Crate(p.x,p.y+128);
	auto *wall = new GC_Wall(p.x,p.y-128);
	if (!hit(crate) || crate->_lv.x <= 0 || !hit(wall)) return 83;
	crate->_lv.Zero();
	const float damage = tank->GetOwner()->battleResult.damage;
	auto *ram = new GC_Weap_Ram(p.x,p.y);
	ram->Attach(tank);
	other->_lv.Zero();
	if (!hit(other) || other->_lv.x <= 0 || tank->GetOwner()->battleResult.damage <= damage*2) return 82;
	TRACE("IMPACT ordinary=%.2f ram=%.2f",damage,tank->GetOwner()->battleResult.damage-damage);
	const float impact = tank->GetOwner()->battleResult.damage-damage;
	crate->SetHealth(5000,5000);
	wall->SetHealth(5000,5000);
	if (!hit(crate,1200,impact) || !hit(wall,1200,impact)) return 84;
	for (float speed : {9.5f*CELL_SIZE,18.78f*CELL_SIZE})
	{
		other->_lv.Zero();
		other->_av = 0;
		crate->_lv.Zero();
		crate->_av = 0;
		const float before = other->GetHealth();
		if (!hit(other,speed)) return 113;
		const float normalHit = before-other->GetHealth();
		if (!hit(crate,speed,normalHit) || !hit(wall,speed,normalHit)) return 114;
		crate->_lv.Zero();
		crate->_av = 0;
		if (!hit(crate,speed,normalHit,true)) return 115;
		++tank->battleDamage;
		if (!hit(wall,speed,normalHit*1.1f)) return 116;
		--tank->battleDamage;
	}
	const float playerDamage = tank->GetOwner()->battleResult.damage;
	crate->_lv.Zero();
	if (!hit(crate,60) || !hit(wall,60)) return 85;
	crate->_lv.Zero();
	g_level->_time = 10;
	if (!hit(crate,1200,impact) || !hit(wall,1200,impact)) return 86;
	g_level->_time = 60;
	crate->_lv.Zero();
	crate->SetHealth(30,30);
	wall->SetHealth(50,50);
	if (!hit(crate,9.5f*CELL_SIZE,-1) || !hit(wall,18.78f*CELL_SIZE,-1)) return 87;
	auto *concrete = new GC_Wall_Concrete(p.x,p.y-256);
	if (!hit(concrete) || tank->GetOwner()->battleResult.damage != playerDamage) return 88;
	TRACE("ROYALE_COLLISIONS_OK");
	return 0;
}

// Run with "test.exe <seed> --check-balance" in a royale.py worker directory.
static int CheckRoyaleBalance(GC_Vehicle *attacker, GC_Vehicle *target)
{
	const vec2d p = attacker->GetPos();
	auto *crate = new GC_pu_Ammo(p.x, p.y);
	const int expected[] = {32,54,14,42,12,900,14,40,210,400};
	for (int i = 0; i < GC_Vehicle::AmmoTypes; ++i)
		if (GC_Vehicle::AmmoPack(i) != expected[i] || crate->contents[i] != expected[i]) return 10;

	auto *cannon = new GC_Weap_Cannon(p.x, p.y);
	cannon->Attach(attacker);
	if (fabsf(cannon->_timeReload - bal::cannon_reload * 1.05f) > 0.0001f) return 11;
	auto *gauss = new GC_Weap_Gauss(p.x, p.y);
	gauss->Attach(attacker);
	if (fabsf(gauss->_timeReload - bal::royale_gauss_interval) > 0.5f/60) return 12;
	auto *flamer = new GC_Weap_Zippo(p.x, p.y);
	flamer->Attach(attacker);
	AIWEAPSETTINGS settings = {};
	flamer->SetupAI(&settings);
	if (settings.fAttackRadius_max != 12 * CELL_SIZE ||
		settings.fProjectileSpeed != SPEED_FIRE * 1.5f) return 13;

	// Real input at t=0 must immediately consume ammo. Isolate the damage
	// field by expiring a spark before its first collision step.
	g_level->_time = 0;
	const int slot = GC_Vehicle::AmmoIndex(flamer);
	const int ammo = attacker->battleAmmo[slot];
	attacker->_stateReal._bState_Fire = true;
	attacker->TimeStepFixed(1.f/60);
	attacker->_stateReal._bState_Fire = false;
	flamer->TimeStepFixed(1.f/60);
	if (attacker->battleAmmo[slot] != ammo-1) return 126;
	auto *spark = new GC_FireSpark(target->GetPos()+vec2d(3,0),vec2d(600,0),attacker,attacker->GetOwner(),false);
	if (fabsf(spark->GetHitDamage()-DAMAGE_FIRE_HIT*2.4f)>0.0001f) return 127;
	const float beforeBurn = target->GetHealth();
	spark->SetLifeTime(0);
	spark->TimeStepFixed(0.1f);
	if (fabsf(beforeBurn-target->GetHealth()-DAMAGE_FIRE*2.4f*0.8f*0.1f)>0.001f) return 128;
	TRACE("ROYALE_FIRE_OK hit=%.3f burn=%.3f",DAMAGE_FIRE_HIT*2.4f,DAMAGE_FIRE*2.4f);

	auto *ram = new GC_Weap_Ram(p.x, p.y);
	ram->Attach(attacker);
	const float hp = target->GetHealth();
	target->TakeDamage(20, target->GetPos(), attacker->GetOwner());
	if (fabsf(hp - target->GetHealth() - 20) > 0.001f) return 14;
	target->TakeDamage(20, target->GetPos(), attacker->GetOwner(), attacker);
	if (fabsf(hp - target->GetHealth() - 43) > 0.001f) return 15;
	for (int n : {1,2})
	{
		const float before = target->GetHealth();
		auto *shield = new GC_pu_Shield(target->GetPos().x, target->GetPos().y);
		shield->DisableRespawn();
		shield->Attach(target);
		if (target->battleArmor != n || target->GetHealth() != before) return 22;
		target->TakeDamage(10, target->GetPos(), attacker->GetOwner());
		if (fabsf(before - target->GetHealth() - 10 / (1 + 0.1f*n)) > 0.001f) return 23;
	}

	auto update = [](float seconds) {
		g_level->_time = seconds;
		g_level->UpdateAirDrops(g_level->BattleArea());
	};
	auto &drops = g_level->drops;
	for (size_t i=0; i<std::size(Level::DropTimes); ++i)
	{
		const float landing = Level::DropTimes[i];
		update(landing-10.1f);
		if (drops[i].Countdown(g_level->_time) != -1) return 129;
		if (i == 2) break;
		update(landing-10);
		for (int left=10; left>=0; --left)
			if (drops[i].Countdown(landing-left+0.5f) != left) return 130;
		if (drops[i].Countdown(landing+1) != -1) return 131;
	}
	if (drops[0].landing != 120 || drops[1].landing != 240 || drops[2].Active()) return 16;
	update(290);
	if (drops[2].landing != 300 || !g_level->IsDropMarked(2, 3) || g_level->IsDropMarked(2, 4)) return 17;
	auto *finish = dynamic_cast<GC_Actor*>(g_level->FindObject("battle_final"));
	if (!finish || (finish->GetPos() - drops[2].pos).sqr() > 0.01f) return 18;
	attacker->MoveTo(drops[2].pos);
	update(299);
	if (!drops[2].Active()) return 19;
	update(300);
	if (!drops[2].open || !(attacker->GetOwner()->checkedDrops & 4) || drops[2].Countdown(300) != 0) return 20;
	update(360);
	if (drops[3].landing != 0) return 21;

	// Fire the actual weapons. A plain bullet (e.g. a Ripper fragment) must
	// not receive the minigun bonus even while its owner carries a minigun.
	const vec2d centre(175*CELL_SIZE+16,175*CELL_SIZE+16);
	attacker->MoveTo(centre);
	attacker->SetDirection(vec2d(1,0));
	attacker->GetVisual()->SyncWithParent();
	GC_Weapon *ac = new GC_Weap_AutoCannon(centre.x,centre.y);
	ac->Attach(attacker);
	ac->TimeStepFixed(0.15f);
	ac->Fire();
	ac->TimeStepFixed(0.1f);
	if (!ac->_crosshair || (ac->_crosshair->GetDirection()-vec2d(ac->_time*5)).sqr() > 0.0001f) return 117;
	GC_Weapon *mg = new GC_Weap_Minigun(centre.x,centre.y);
	mg->Attach(attacker);
	mg->ProcessRotate(1.f/60);
	mg->Fire();
	mg->TimeStepFixed(1.f/60);
	int bullets = 0, shells = 0;
	FOREACH(g_level->GetList(LIST_projectiles), GC_Projectile, shot)
	{
		if (dynamic_cast<GC_ACBullet*>(shot))
		{
			if (fabsf(shot->GetHitDamage()-DAMAGE_ACBULLET*1.05f)>0.0001f) return 118;
			++shells;
		}
		if (dynamic_cast<GC_Bullet*>(shot))
		{
			if (fabsf(shot->GetHitDamage()-DAMAGE_BULLET*1.15f)>0.0001f) return 119;
			++bullets;
		}
	}
	if (bullets!=1 || shells!=1) return 120;
	auto *fragment = new GC_Bullet(centre,vec2d(1200,0),attacker,attacker->GetOwner(),false);
	if (fragment->GetHitDamage()!=DAMAGE_BULLET) return 121;

	// The two shield bonuses and a single-use medkit should survive the explosion.
	const vec2d wreck = centre+vec2d(0,128);
	target->MoveTo(wreck);
	if (!target->TakeDamage(100000,wreck,attacker->GetOwner())) return 122;
	SafePtr<GC_pu_Health> medkit;
	int shields = 0;
	FOREACH(g_level->GetList(LIST_pickups), GC_Pickup, item)
	{
		if (item->IsKilled() || !item->GetVisible() || (item->GetPos()-wreck).len()>16) continue;
		if (auto *health = dynamic_cast<GC_pu_Health*>(item))
		{
			if (medkit || health->HasRespawnPoint()) return 123;
			medkit = WrapRawPtr(health);
		}
		if (dynamic_cast<GC_pu_Shield*>(item)) ++shields;
	}
	if (!medkit || shields!=2) return 124;
	const float beforePickup = attacker->GetHealth();
	attacker->MoveTo(wreck);
	static_cast<GC_Object*>(GetRawPtr(medkit))->TimeStepFixed(1.f/60);
	if (!medkit->IsKilled() || attacker->GetHealth()!=beforePickup+100) return 125;
	TRACE("ROYALE_LOOT_OK minigun=%.3f autocannon=%.3f medkit=100 shields=%d",DAMAGE_BULLET*1.15f,DAMAGE_ACBULLET*1.05f,shields);
	TRACE("ROYALE_BALANCE_OK");
	return 0;
}

// Run with "test.exe <seed> --check-edges" in a royale.py worker directory.
static int CheckRoyaleEdges(GC_Player *player, GC_Player *other)
{
	constexpr float dt = 1.0f / 60;
	auto *tank = player->GetVehicle();
	const float hp = tank->GetHealth();
	const float w = g_level->_sx, h = g_level->_sy;
	const float lane = 35 * CELL_SIZE;
	const vec2d starts[] = {{32,lane}, {w-32,lane}, {lane,32}, {lane,h-32},
		{32,32}, {w-32,32}, {32,h-32}, {w-32,h-32}};
	const vec2d outward[] = {{-1,0}, {1,0}, {0,-1}, {0,1}, {-1,-1}, {1,-1}, {-1,1}, {1,1}};
	for (float t : {10.0f, 60.0f, Level::BattleShrinkStart - dt})
	{
		g_level->_time = t;
		for (size_t i = 0; i < std::size(starts); ++i)
		{
			tank->MoveTo(starts[i]);
			tank->SetDirection(vec2d(0.65f));
			tank->_av = 3;
			tank->_lv = outward[i] * 2400;
			auto *visual = tank->GetVisual();
			visual->SyncWithParent();
			visual->TimeStepFixed(dt);
			GC_RigidBodyDynamic::ProcessResponse(dt);
			tank->TimeStepFixed(dt);
			GC_RigidBodyDynamic::ProcessResponse(dt);
			g_level->AdvanceBattleRoyale();
			if (!player->GetVehicle() || tank->GetHealth() != hp) return 30;
			const vec2d p = tank->GetPos(), d = tank->GetDirection();
			if ((p - visual->GetPos()).sqr() > 0.0001f) return 31;
			const float x = fabsf(d.x)*tank->GetHalfLength() + fabsf(d.y)*tank->GetHalfWidth();
			const float y = fabsf(d.y)*tank->GetHalfLength() + fabsf(d.x)*tank->GetHalfWidth();
			if (p.x < x || p.x > w-x || p.y < y || p.y > h-y ||
				tank->_lv.x * outward[i].x > 0 || tank->_lv.y * outward[i].y > 0) return 32;
		}
	}
	tank->_av = 0;
	tank->SetDirection(vec2d(0,1));
	tank->MoveTo(vec2d(tank->GetHalfWidth(),lane));
	tank->_lv = vec2d(-100,150);
	tank->TimeStepFixed(dt);
	GC_RigidBodyDynamic::ProcessResponse(dt);
	if (tank->GetPos().y <= lane || tank->_lv.y <= 0 || tank->_lv.x != 0) return 33;
	const float edge = tank->GetPos().x;
	tank->_lv = vec2d(150,0);
	tank->TimeStepFixed(dt);
	GC_RigidBodyDynamic::ProcessResponse(dt);
	if (tank->GetPos().x <= edge) return 34;

	g_level->_time = Level::BattleShrinkStart;
	tank->_lv = vec2d(-2400,0);
	tank->TimeStepFixed(dt);
	GC_RigidBodyDynamic::ProcessResponse(dt);
	g_level->AdvanceBattleRoyale();
	if (player->GetVehicle() || player->battleResult.place != 25) return 35;
	g_level->_time += 20;
	const auto area = g_level->BattleArea();
	other->GetVehicle()->MoveTo(vec2d(area.left - 1, h/2));
	g_level->AdvanceBattleRoyale();
	if (other->GetVehicle() || other->battleResult.place != 24) return 36;
	TRACE("ROYALE_EDGES_OK");
	return 0;
}

static int CheckFlagBots(GC_Player *a, GC_Player *b)
{
	const vec2d center = g_level->BattleFlagCenter();
	for (auto *p : {a,b})
	{
		const vec2d dir = p == a ? vec2d(1,0) : vec2d(-1,0);
		auto *v = p->GetVehicle();
		v->MoveTo(center - dir * ((p == a ? 3 : 6)*CELL_SIZE));
		v->SetDirection(dir);
		v->GetVisual()->SyncWithParent();
	}
	g_level->_time = Level::BattleDuration-12;
	g_level->AdvanceBattleRoyale();
	if (g_level->BattleFlagOwner() || g_level->_limitHit) return 65;
	bool captured = false;
	for (int i=0; i<800 && !g_level->_limitHit; ++i)
	{
		g_level->Step(ControlPacketVector(),1.0f/60);
		if (g_level->BattleFlagOwner()) captured = true;
	}
	if (!captured || !g_level->_limitHit) return 66;
	auto *owner = g_level->BattleFlagOwner();
	if (a->GetVehicle() && b->GetVehicle() && (!owner || owner->battleResult.place!=1)) return 67;
	TRACE("ROYALE_BOTS_OK");
	return 0;
}

// Exercise the actual final junction and all end conditions, including a
// contested flag and a snapshot taken while its owner is outside the circle.
static int CheckRoyaleFlag(GC_Player *a, GC_Player *b, GC_Player *c, int seed)
{
	auto &level = *g_level;
	const vec2d center = level.BattleFlagCenter();
	FRECT prev = level.BattleArea(0);
	for (int ring=1; ring<=level.BattleLastRing(); ++ring)
	{
		const auto r = level.BattleArea(ring);
		if (r.left < prev.left || r.right > prev.right || r.top < prev.top || r.bottom > prev.bottom) return 50;
		prev = r;
	}
	if (prev.right-prev.left != 15*CELL_SIZE || prev.bottom-prev.top != 15*CELL_SIZE ||
	    prev.left+prev.right != 2*center.x || prev.top+prev.bottom != 2*center.y) return 51;
	auto update = [&](float time) {
		level._time = time;
		level.AdvanceBattleRoyale();
	};
	const vec2d side(5*CELL_SIZE,0);
	a->GetVehicle()->MoveTo(center);
	b->GetVehicle()->MoveTo(center+side);
	c->GetVehicle()->MoveTo(center-side);
	update(359.99f);
	if (level.BattleFlagActive() || level.BattleFlagOwner() || level.BattleArea().left == prev.left) return 52;
	update(360);
	if (!level.BattleFlagActive() || level.BattleFlagOwner()!=a || level.BattleArea().left != prev.left) return 53;
	a->GetVehicle()->MoveTo(center-vec2d(30,0));
	b->GetVehicle()->MoveTo(center+vec2d(30,0));
	update(365);
	if (level.BattleFlagOwner()!=a || level._limitHit) return 54;
	a->GetVehicle()->MoveTo(center+vec2d(0,150));
	update(370);
	if (level.BattleFlagOwner()!=b) return 55;
	b->GetVehicle()->MoveTo(center+side);
	update(380);
	if (level.BattleFlagOwner()!=b || level._limitHit) return 56;
	switch (seed%4)
	{
	case 0:
	{
		const auto name = b->GetNick();
		const auto bits = b->checkedDrops;
		std::vector<char> snapshot;
		level.SaveSnapshot(snapshot);
		level.LoadSnapshot(snapshot,0);
		auto *owner = level.BattleFlagOwner();
		if (!owner || owner->GetNick()!=name || owner->checkedDrops!=bits) return 57;
		update(420);
		if (owner->battleResult.place!=1) return 58;
		break;
	}
	case 1:
		b->GetVehicle()->SetHealthCur(1);
		update(419.99f);
		if (level._limitHit || level.BattleArea().right != prev.right) return 59;
		update(420);
		if (b->battleResult.place!=1 || a->battleResult.place==1 || c->battleResult.place==1) return 60;
		break;
	case 2:
		b->GetVehicle()->MoveTo(center+side*2);
		update(390);
		if (level.BattleFlagOwner() || level._limitHit) return 61;
		a->GetVehicle()->MoveTo(center+vec2d(30,0));
		c->GetVehicle()->MoveTo(center-vec2d(30,0));
		update(420);
		if (level.BattleFlagOwner() || a->battleResult.place==1 || c->battleResult.place==1) return 62;
		break;
	case 3:
		b->GetVehicle()->MoveTo(center+side*2);
		c->GetVehicle()->MoveTo(center-side*2);
		update(390);
		if (a->battleResult.place!=1 || a->battleResult.seconds!=390 || level.BattleFlagOwner()) return 63;
		break;
	}
	if (!level._limitHit) return 64;
	TRACE("ROYALE_FLAG_OK");
	return 0;
}

// Measure actual ammunition consumption at the default network tick rate.
// This includes charge time and magazine changes, unlike _timeReload alone.
static int CheckReloads(GC_Vehicle *tank)
{
	const vec2d p(175*CELL_SIZE+16,175*CELL_SIZE+16);
	tank->MoveTo(p);
	tank->SetDirection(vec2d(1,0));
	tank->GetVisual()->SyncWithParent();
	GC_Weapon *guns[] = {
		new GC_Weap_RocketLauncher(p.x,p.y), new GC_Weap_AutoCannon(p.x,p.y),
		new GC_Weap_Cannon(p.x,p.y), new GC_Weap_Plazma(p.x,p.y),
		new GC_Weap_Gauss(p.x,p.y), new GC_Weap_Ram(p.x,p.y),
		new GC_Weap_BFG(p.x,p.y), new GC_Weap_Ripper(p.x,p.y),
		new GC_Weap_Minigun(p.x,p.y), new GC_Weap_Zippo(p.x,p.y)
	};
	constexpr float dt = 1.f/60;
	for (auto *gun : guns)
	{
		gun->Attach(tank);
		gun->ProcessRotate(dt);
		const int slot = GC_Vehicle::AmmoIndex(gun);
		int &ammo = tank->battleAmmo[slot];
		ammo = 1000;
		std::vector<int> shots;
		for (int tick=0; tick<(slot == 6 ? 1400 : 600); ++tick)
		{
			const int before = ammo;
			gun->Fire();
			gun->TimeStepFixed(dt);
			if (ammo < before) shots.push_back(tick);
			FOREACH_SAFE(g_level->GetList(LIST_projectiles), GC_Projectile, shot)
				if (!shot->IsKilled()) shot->Kill();
		}
		if (shots.size() < 2) return 132;
		int gap = 0;
		for (size_t i=1; i<shots.size(); ++i) gap = std::max(gap,shots[i]-shots[i-1]);
		TRACE("RELOAD slot=%d shots=%d first=%d interval=%d maxGap=%d last=%d",
			slot,int(shots.size()),shots.front(),shots[1]-shots[0],gap,shots.back());
		// At 60 Hz check the whole gap and the cadence inside a burst.
		if (slot == 0 && (shots.size() < 7 || gap != 86 || shots[1]-shots[0] != 8 || shots[6]-shots[5] != 86)) return 133;
		if (slot == 1 && (shots.size() < 31 || gap != 129 || shots[1]-shots[0] != 9 || shots[30]-shots[29] != 129)) return 134;
		if (slot == 4 && gap != 180) return 135;
		if (slot == 6 && gap != 450) return 136;
	}
	// Force one bounce and then a burst. The multiplier applies to actual
	// damage, not the energy used to decide how many bounces remain.
	auto *wall = new GC_Wall(p.x+96,p.y);
	wall->SetHealth(500,500);
	SafePtr<GC_Disk> disk(new GC_Disk(p+vec2d(24,0),vec2d(1000,0),tank,tank->GetOwner(),false));
	const float base = disk->GetHitDamage();
	disk->TimeStepFixed(0.1f);
	if (disk->IsKilled() || fabsf(500-wall->GetHealth()-1.1f*base)>0.001f ||
	    fabsf(disk->GetHitDamage()-(base-DAMAGE_DISK_FADE))>0.001f) return 137;
	disk->Kill();
	SafePtr<GC_Disk> last(new GC_Disk(p+vec2d(24,0),vec2d(1000,0),tank,tank->GetOwner(),false));
	last->SetHitDamage(DAMAGE_DISK_FADE);
	last->TimeStepFixed(0.1f);
	int fragments = 0;
	FOREACH(g_level->GetList(LIST_projectiles), GC_Projectile, shot)
		if (!shot->IsKilled() && dynamic_cast<GC_Bullet*>(shot))
		{
			if (fabsf(shot->GetHitDamage()-DAMAGE_BULLET*1.1f)>0.0001f) return 138;
			++fragments;
		}
	if (!last->IsKilled() || fragments != 14) return 139;
	TRACE("RIPPER_OK disk=%.3f fragment=%.3f",1.1f*base,1.1f*DAMAGE_BULLET);
	TRACE("ROYALE_RELOAD_OK");
	return 0;
}

static int CheckRoyaleDoors(GC_Vehicle *tank)
{
	bool horizontal = false, vertical = false;
	FOREACH(g_level->GetList(LIST_objects), GC_Object, obj)
	{
		auto *door = dynamic_cast<GC_SlidingDoor*>(obj);
		if (!door) continue;
		const vec2d p = door->GetPos(), axis = door->GetDirection();
		const vec2d normal(-axis.y, axis.x);
		const vec2d a = p - normal*64, b = p + normal*64;
		if (axis.x) horizontal = true;
		else vertical = true;
		if (door->GetFrameCount()!=13 || door->GetHalfLength()!=48 || door->GetHalfWidth()!=16 ||
			door->GetCurrentFrame()!=0 || door->GetPassability()!=0) return 140;
		const auto blocked = [&] {
			vec2d point, n;
			float depth;
			return door->CollideWithRect(vec2d(18,18),p,normal,point,n,depth);
		};
		tank->SetDirection(normal);
		const float threshold = door->GetHalfWidth()+2.5f*tank->GetHalfLength();
		tank->MoveTo(p-normal*(threshold+1));
		door->TimeStepFixed(0.2f);
		if (door->GetCurrentFrame()!=0 || !blocked() || g_level->HasLineOfSight(a,b)) return 141;
		if (door->TakeDamage(10000,p,nullptr) || door->IsKilled()) return 142;
		tank->MoveTo(p-normal*threshold);
		door->TimeStepFixed(0.08f);
		if (door->GetCurrentFrame()==0 || door->GetCurrentFrame()==12) return 143;
		door->TimeStepFixed(0.08f);
		tank->MoveTo(p);
		door->TimeStepFixed(1.f);
		if (door->GetCurrentFrame()!=12 || blocked() || !g_level->HasLineOfSight(a,b)) return 144;
		tank->MoveTo(b);
		for (int i=0; i<45; ++i) door->TimeStepFixed(1.f/60);
		if (door->GetCurrentFrame()!=0 || !blocked() || g_level->HasLineOfSight(a,b)) return 145;
		for (float speed : {5.5f, 9.f, 12.88f, 18.78f, 22.f})
		for (int sign : {-1,1})
		for (int fps : {30,60})
		{
			const float dt=1.f/fps;
			const vec2d dir=normal*float(sign);
			tank->SetDirection(dir);
			tank->_lv=dir*(speed*CELL_SIZE);
			// Start just outside the sensor to exercise the worst tick alignment.
			for (float distance=threshold+0.01f; distance>0; distance-=speed*CELL_SIZE*dt)
			{
				tank->MoveTo(p-dir*distance);
				door->TimeStepFixed(dt);
				vec2d point,n;
				float depth;
				if (door->CollideWithRect(vec2d(tank->GetHalfLength(),tank->GetHalfWidth()),
					tank->GetPos()+tank->_lv*dt,dir,point,n,depth)) return 148;
			}
			tank->_lv.Zero();
			tank->MoveTo(b);
			for (int i=0; i<45; ++i) door->TimeStepFixed(1.f/60);
			if (!blocked()) return 149;
		}
		if (horizontal && vertical) break;
	}
	if (!horizontal || !vertical) return 146;
	TRACE("ROYALE_DOORS_OK");
	return 0;
}

// One match per process. Keep the normal roster, simulation steps and scorekeeping.
void ZodApp::Idle()
{
	const bool check = __argc == 3 && !strcmp(__argv[2], "--check-balance");
	const bool reload = __argc == 3 && !strcmp(__argv[2], "--check-reload");
	const bool edges = __argc == 3 && !strcmp(__argv[2], "--check-edges");
	const bool crates = __argc == 3 && !strcmp(__argv[2], "--check-crates");
	const bool flag = __argc == 3 && !strcmp(__argv[2], "--check-flag");
	const bool flagBots = __argc == 3 && !strcmp(__argv[2], "--check-bots");
	const bool range = __argc == 3 && !strcmp(__argv[2], "--check-range");
	const bool collisions = __argc == 3 && !strcmp(__argv[2], "--check-collisions");
	const bool visual = __argc == 3 && !strcmp(__argv[2], "--check-visual");
	const bool combat = __argc == 3 && !strcmp(__argv[2], "--check-combat");
	const bool speed = __argc == 3 && !strcmp(__argv[2], "--check-speed");
	const bool doors = __argc == 3 && !strcmp(__argv[2], "--check-doors");
	const int seed = (__argc == 2 || check || reload || edges || crates || flag || flagBots || range || collisions || visual || combat || speed || doors) ? atoi(__argv[1]) : 0;
	if (seed <= 0) { PostQuitMessage(2); return; }
	g_level->Clear();
	g_level->init_newdm(g_fs->Open("maps/check.map")->QueryStream(), seed);
	g_conf.sv_nightmode.Set(false);
	GC_PlayerLocal *viewer = nullptr;
	if (visual)
	{
		viewer = new GC_PlayerLocal();
		viewer->SetClass("default");
		viewer->SetNick("Player");
	}
	g_level->PrepareMapRoster();

	struct Exposure
	{
		int frames = 0, dry = 0, spent = 0, empty = 0, kills = 0;
		float damage = 0;
	};
	constexpr int none = GC_Vehicle::AmmoTypes;
	struct Record
	{
		GC_Player *player;
		Exposure byGun[none+1] = {};
		int first = none, last = none, ammo = 0, kills = 0, firstShot = 0;
		float damage = 0, distance = 0, edge = 0;
		vec2d pos = vec2d(0,0);
		bool zone = false;
	};
	std::vector<Record> bots;
	FOREACH(g_level->GetList(LIST_players), GC_Player, p)
		if (!p->IsKilled() && p->GetVehicle()) bots.push_back({p});
	if (bots.size() != 25 || !g_level->IsBattleRoyale()) { PostQuitMessage(3); return; }
	if (doors)
	{
		PostQuitMessage(CheckRoyaleDoors(bots[0].player->GetVehicle()));
		return;
	}
	if (reload)
	{
		PostQuitMessage(CheckReloads(bots[0].player->GetVehicle()));
		return;
	}
	if (combat || speed)
	{
		auto test = combat ? CheckRoyaleCombat : CheckRoyaleSpeed;
		PostQuitMessage(test(bots[0].player->GetVehicle(), bots[1].player->GetVehicle()));
		return;
	}
	if (visual)
	{
		PostQuitMessage(CheckFlightVisuals(viewer->GetVehicle()));
		return;
	}
	if (collisions)
	{
		PostQuitMessage(CheckRoyaleCollisions(bots[0].player->GetVehicle(), bots[1].player->GetVehicle()));
		return;
	}
	if (range)
	{
		PostQuitMessage(CheckRoyaleRange(bots[0].player->GetVehicle(), bots[1].player->GetVehicle()));
		return;
	}
	if (flagBots)
	{
		PostQuitMessage(CheckFlagBots(bots[0].player, bots[1].player));
		return;
	}
	if (flag)
	{
		PostQuitMessage(CheckRoyaleFlag(bots[0].player, bots[1].player, bots[2].player, seed));
		return;
	}
	if (crates)
	{
		PostQuitMessage(CheckRoyaleCrates(bots[0].player, seed));
		return;
	}
	if (edges)
	{
		PostQuitMessage(CheckRoyaleEdges(bots[0].player, bots[1].player));
		return;
	}
	if (check)
	{
		PostQuitMessage(CheckRoyaleBalance(bots[0].player->GetVehicle(), bots[1].player->GetVehicle()));
		return;
	}

	constexpr float dt = 1.0f/60;
	for (int frame=1; frame <= (Level::BattleDuration+1)*60 && !g_level->_limitHit; ++frame)
	{
		g_level->Step(ControlPacketVector(), dt);
		for (auto it = g_level->ts_floating.safe_begin(); it != g_level->ts_floating.end(); ++it)
			(*it)->TimeStepFloat(dt);
		FOREACH_SAFE(g_level->GetList(LIST_sounds), GC_Sound, sound) sound->KillWhenFinished();
		const auto area = g_level->BattleArea();
		for (auto &b : bots)
		{
			const auto &score = b.player->battleResult;
			auto &prev = b.byGun[b.last];
			prev.damage += score.damage - b.damage;
			prev.kills += score.kills - b.kills;
			b.damage = score.damage;
			b.kills = score.kills;
			auto v = b.player->GetVehicle();
			if (!v)
			{
				if (score.seconds == g_level->_time)
					b.zone = b.pos.x < area.left || b.pos.y < area.top || b.pos.x >= area.right || b.pos.y >= area.bottom;
				continue;
			}
			auto pos = v->GetPos();
			if (frame > 1) b.distance += (pos-b.pos).len()/CELL_SIZE;
			b.pos = pos;
			if (std::min({pos.x-area.left, area.right-pos.x, pos.y-area.top, area.bottom-pos.y}) < 10*CELL_SIZE)
				b.edge += dt;
			if (b.last != none && v->battleAmmo[b.last] < b.ammo)
			{
				prev.spent += b.ammo - v->battleAmmo[b.last];
				if (!v->battleAmmo[b.last]) ++prev.empty;
				if (!b.firstShot) b.firstShot = frame;
			}
			int slot = GC_Vehicle::AmmoIndex(v->GetWeapon());
			b.last = slot < 0 ? none : slot;
			b.ammo = slot < 0 ? 0 : v->battleAmmo[slot];
			if (b.first == none) b.first = b.last;
			auto &gun = b.byGun[b.last];
			++gun.frames;
			if (!b.ammo) ++gun.dry;
		}
	}
	if (!g_level->_limitHit) { PostQuitMessage(4); return; }
	FILE *out = fopen("result.csv","w");
	if (!out) { PostQuitMessage(5); return; }
	fprintf(out,"seed,bot,end,place,win,seconds,zone,first,last,left,shot,tiles,edge,gun,frames,dry,spent,empty,kills,damage\n");
	for (size_t i=0; i<bots.size(); ++i)
	{
		const auto &b = bots[i];
		const auto &r = b.player->battleResult;
		for (int k=0; k<=none; ++k)
		{
			const auto &g = b.byGun[k];
			if (!g.frames && !g.damage && !g.spent && k != b.last) continue;
			fprintf(out,"%d,%d,%.3f,%d,%d,%.3f,%d,%d,%d,%d,%.2f,%.2f,%.2f,%d,%d,%d,%d,%d,%d,%.3f\n",
				seed,int(i),g_level->_time,r.place,r.place==1 && b.player->GetVehicle()!=nullptr,r.seconds,b.zone,
				b.first,b.last,b.ammo,b.firstShot*dt,b.distance,b.edge,k,g.frames,g.dry,g.spent,g.empty,g.kills,g.damage);
		}
	}
	fclose(out);
	PostQuitMessage(0);
}
