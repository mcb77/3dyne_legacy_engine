/*
 * 3dyne Legacy Engine GPL Source Code
 *
 * Classic Doom/Quake placed enemy monsters (obj "monster"):
 * IDLE/GUARD -> ALERT (vision cone / gunshot / damage) -> CHASE ->
 * telegraphed WINDUP -> ATTACK -> PAIN -> permanent DEAD/GIBBED.
 */

// at_monster.cpp

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sv_state.h"

#include "l_head.h"
#include "l_defs.h"

#include "s_mem.h"
#include "lib_hobj.h"
#include "shock.h"
#include "events.h"

typedef enum
{
	monAI_idle = 0,
	monAI_chase,
	monAI_windup,
	monAI_pain,
	monAI_dead
} monAIState;

typedef struct at_monster_s
{
	ati_t		atif;

	// class & config
	monsterStyle	style;
	bool_t		ambush;
	bool_t		flying;
	int		max_health;
	fp_t		move_speed;
	fp_t		attack_range;
	fp_t		min_range;
	msec_t		windup_ms;
	msec_t		cooldown_ms;
	int		pain_chance;	// 0..100

	// physics & transform
	vec3d_t		origin;
	vec3d_t		pos_move;
	vec3d_t		velocity;
	vec3d_t		rel_min;
	vec3d_t		rel_max;
	fp_t		lon;		// yaw degrees (0 = +Z)
	fp_t		target_lon;
	bool_t		is_ground;
	bool_t		is_walking;
	vec3d_t		ground_norm;

	// AI & combat state
	monAIState	ai_state;
	int		health;
	bool_t		is_gibbed;
	unique_t	id_target;
	vec3d_t		last_seen_pos;
	bool_t		has_last_seen;

	msec_t		time_state_end;
	msec_t		time_next_attack;
	msec_t		time_attack_anim;
	msec_t		time_next_steer;
	msec_t		time_next_los;
	msec_t		time_last_hurt;
	msec_t		time_last_hazard_dmg;
	bool_t		cached_los;
	fp_t		steer_lon;

	int		move_flags;
} at_monster_t;

static void MonsterEmitGfx( vec3d_t origin, gfxStyle gfx )
{
	byte_iter_t frm;
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, UNIQUE_INVALIDE );
	ByteIter_Packi( &frm, eventType_client_gfx_create );
	ByteIter_Packi( &frm, gfx );
	ByteIter_Pack3fv( &frm, origin );
	PackFrame_End( bi_out, &frm );
}

static fp_t MonNormAngle( fp_t a )
{
	while ( a > 180.0f ) a -= 360.0f;
	while ( a < -180.0f ) a += 360.0f;
	return a;
}

static bool_t MonsterHasLOS( vec3d_t from, vec3d_t to )
{
	vec3d_t delta, dir, cur;
	fp_t dist, traveled = 0.0f;

	Vec3dSub( delta, to, from );
	dist = Vec3dLen( delta );
	if ( dist < 8.0f )
		return true;
	Vec3dScale( dir, 1.0f / dist, delta );
	Vec3dCopy( cur, from );

	while ( traveled < dist )
	{
		fp_t step = ( dist - traveled < 256.0f ) ? ( dist - traveled ) : 256.0f;
		fp_t u = L_TraceClipLineMove( cur, dir, step );
		if ( u < 0.99f )
			return false;
		Vec3dMA( cur, step, dir, cur );
		traveled += step;
	}
	return true;
}

static bool_t MonsterGetTargetOrigin( ati_t *target, vec3d_t out )
{
	if ( !target || !target->ftbl->Get3fv )
		return false;
	target->ftbl->Get3fv( target, atiP_origin3fv, out );
	return true;
}

static void MonsterWake( at_monster_t *mon, ati_t *target )
{
	if ( mon->ai_state != monAI_idle )
		return;

	mon->ai_state = monAI_chase;
	if ( target )
	{
		mon->id_target = target->id;
		if ( MonsterGetTargetOrigin( target, mon->last_seen_pos ) )
			mon->has_last_seen = true;
	}
	mon->time_next_attack = sv_time + 450 + ( rand() % 350 );
	MonsterEmitGfx( mon->origin, gfxStyle_monster_alert );
}

/*
  ==============================
  L_AlertMonstersAt
  Classic Doom gunshot/combat wake-up for idle non-ambush monsters
  ==============================
*/
void L_AlertMonstersAt( vec3d_t pos, fp_t radius, ati_t *instigator )
{
	ati_t *ati;

	for ( ati = sv_run.head.next; ati != &sv_run.tail; ati = ati->next )
	{
		if ( !ati->ati_obj || strcmp( ati->ati_obj->type, "monster" ) )
			continue;

		at_monster_t *mon = ADDR_OF_BASE( at_monster_t, atif, ati );
		if ( mon->ai_state != monAI_idle || mon->ambush )
			continue;

		vec3d_t d;
		Vec3dSub( d, mon->origin, pos );
		fp_t dist = Vec3dLen( d );
		if ( dist <= radius )
		{
			if ( dist <= radius * 0.55f || MonsterHasLOS( mon->origin, pos ) )
			{
				MonsterWake( mon, instigator );
			}
		}
	}
}

static ati_t * MonsterScanForPlayer( at_monster_t *mon, bool_t check_cone )
{
	ati_t *ati;
	ati_t *best = NULL;
	fp_t best_dist = 960.0f;
	fp_t fwd_x = sinf( mon->lon * D2R );
	fp_t fwd_z = cosf( mon->lon * D2R );

	for ( ati = sv_run.head.next; ati != &sv_run.tail; ati = ati->next )
	{
		if ( !ati->ati_obj || strcmp( ati->ati_obj->type, "player" ) )
			continue;

		vec3d_t porg, d;
		if ( !MonsterGetTargetOrigin( ati, porg ) )
			continue;

		Vec3dSub( d, porg, mon->origin );
		fp_t dist = Vec3dLen( d );
		if ( dist >= best_dist )
			continue;

		if ( check_cone && dist > 160.0f )
		{
			fp_t horiz = sqrtf( d[0] * d[0] + d[2] * d[2] );
			if ( horiz > 1.0f )
			{
				fp_t dot = ( d[0] * fwd_x + d[2] * fwd_z ) / horiz;
				if ( dot < -0.25f ) // ~210 deg forward awareness cone
					continue;
			}
		}

		if ( MonsterHasLOS( mon->origin, porg ) )
		{
			best_dist = dist;
			best = ati;
		}
	}
	return best;
}

static void MonsterCheckGround( at_monster_t *mon )
{
	vec3d_t v, clip_pos, clip_norm;
	fp_t scale;

	Vec3dCopy( v, mon->pos_move );
	v[1] -= 4.0f;
	scale = L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, mon->pos_move, v, clip_pos, clip_norm );

	if ( scale == 1.0f )
	{
		mon->is_ground = false;
		mon->is_walking = false;
	}
	else if ( scale >= 0.0f )
	{
		if ( mon->velocity[1] > 0.0f )
		{
			mon->is_ground = false;
			mon->is_walking = false;
			return;
		}
		mon->is_ground = true;
		Vec3dCopy( mon->ground_norm, clip_norm );
		if ( clip_norm[1] > 0.7f )
		{
			mon->is_walking = true;
			Vec3dCopy( mon->pos_move, clip_pos );
		}
		else
		{
			mon->is_walking = false;
		}
	}
}

static fp_t MonsterProbeDir( at_monster_t *mon, fp_t angle_deg, fp_t dist )
{
	fp_t rad = angle_deg * D2R;
	vec3d_t to, clip_pos, clip_norm;
	fp_t scale;

	to[0] = mon->origin[0] + sinf( rad ) * dist;
	to[1] = mon->origin[1];
	to[2] = mon->origin[2] + cosf( rad ) * dist;

	scale = L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, mon->origin, to, clip_pos, clip_norm );

	// Grounded monsters avoid stepping off ledges / into lava pits
	if ( !mon->flying && scale > 0.35f )
	{
		vec3d_t drop_to, drop_pos, drop_norm;
		Vec3dCopy( drop_to, clip_pos );
		drop_to[1] -= 96.0f;
		fp_t drop_scale = L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, clip_pos, drop_to, drop_pos, drop_norm );
		if ( drop_scale >= 0.99f )
		{
			scale *= 0.2f;
		}
	}
	return scale;
}

static void MonsterMoveGrounded( at_monster_t *mon, fp_t want_speed, fp_t move_lon )
{
	fp_t damp = powf( 0.72f, sv_delta_sec / 0.1f );

	Vec3dCopy( mon->pos_move, mon->origin );
	MonsterCheckGround( mon );

	if ( mon->ai_state == monAI_dead )
	{
		mon->velocity[0] *= damp;
		mon->velocity[2] *= damp;
		mon->velocity[1] += -640.0f * sv_delta_sec;
		if ( mon->is_ground )
			L_ClipVelocity( mon->velocity, mon->velocity, mon->ground_norm );
		L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec );
		MonsterCheckGround( mon );
		return;
	}

	if ( mon->is_walking && sv_time - mon->time_last_hurt >= 350 )
	{
		fp_t rad = move_lon * D2R;
		mon->velocity[0] = sinf( rad ) * want_speed;
		mon->velocity[2] = cosf( rad ) * want_speed;
		mon->velocity[1] = 0.0f;

		vec3d_t pos_old, vel_old;
		Vec3dCopy( pos_old, mon->pos_move );
		Vec3dCopy( vel_old, mon->velocity );

		if ( !L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec ) )
		{
			// 24-unit micro-step for climbing stairs & curbs
			vec3d_t first_try, first_vel, v, clip_pos, clip_norm;
			Vec3dCopy( first_try, mon->pos_move );
			Vec3dCopy( first_vel, mon->velocity );

			Vec3dCopy( mon->pos_move, pos_old );
			Vec3dCopy( mon->velocity, vel_old );
			Vec3dCopy( v, mon->pos_move );
			v[1] += 24.0f;
			fp_t sc = L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, mon->pos_move, v, clip_pos, clip_norm );
			if ( sc >= 0.99f )
			{
				Vec3dCopy( mon->pos_move, clip_pos );
				L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec );
				Vec3dCopy( v, mon->pos_move );
				v[1] -= 24.0f;
				L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, mon->pos_move, v, clip_pos, clip_norm );
				Vec3dCopy( mon->pos_move, clip_pos );
			}
			else
			{
				Vec3dCopy( mon->pos_move, first_try );
				Vec3dCopy( mon->velocity, first_vel );
			}
		}
	}
	else
	{
		mon->velocity[0] *= damp;
		mon->velocity[2] *= damp;
		mon->velocity[1] += -640.0f * sv_delta_sec;
		if ( mon->is_ground )
			L_ClipVelocity( mon->velocity, mon->velocity, mon->ground_norm );
		L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec );
	}

	MonsterCheckGround( mon );
}

static void MonsterMoveFlying( at_monster_t *mon, vec3d_t goal, fp_t want_speed )
{
	Vec3dCopy( mon->pos_move, mon->origin );

	if ( mon->ai_state == monAI_dead )
	{
		// Dead imp falls to the floor
		mon->velocity[0] *= 0.92f;
		mon->velocity[2] *= 0.92f;
		mon->velocity[1] += -520.0f * sv_delta_sec;
		L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec );
		return;
	}

	if ( want_speed > 1.0f )
	{
		vec3d_t delta;
		Vec3dSub( delta, goal, mon->origin );
		delta[1] += 18.0f; // hover slightly above player eye level
		fp_t dist = Vec3dLen( delta );
		if ( dist > 1.0f )
		{
			Vec3dScale( mon->velocity, want_speed / dist, delta );
		}
	}
	else
	{
		mon->velocity[0] *= 0.85f;
		mon->velocity[1] *= 0.85f;
		mon->velocity[2] *= 0.85f;
	}

	L_VelocityMove( mon->rel_min, mon->rel_max, mon->pos_move, mon->velocity, sv_delta_sec );
}

static void MonsterFireProjectile( at_monster_t *mon, vec3d_t target_pos, fp_t proj_speed, fp_t proj_damage )
{
	vec3d_t dir, spawn_org;
	unique_t id_rocket;
	hobj_t *obj_rocket;

	Vec3dSub( dir, target_pos, mon->origin );
	dir[1] -= 8.0f; // aim at torso
	if ( Vec3dLen( dir ) < 1.0f )
		Vec3dInit( dir, sinf( mon->lon * D2R ), 0.0f, cosf( mon->lon * D2R ) );
	else
		Vec3dUnify( dir );

	Vec3dMA( spawn_org, 28.0f, dir, mon->origin );

	id_rocket = g_api.Map_GetUniqueID();
	obj_rocket = EasyNewClassFromID( "rocket", id_rocket );
	EasyNewVec3d( obj_rocket, "origin", spawn_org );
	EasyNewVec3d( obj_rocket, "dir", dir );
	EasyNewFloat( obj_rocket, "speed", proj_speed );
	EasyNewFloat( obj_rocket, "damage", proj_damage );
	EasyNewClsref( obj_rocket, "owner", mon->atif.ati_obj );

	L_SpawnTmpObject( obj_rocket, ATI_CreateRocket );
}

static ati_t *mon_hit_target = NULL;
static bool_t MonsterHitscanCheck( ati_t *self, ati_t *other )
{
	if ( other != self && !strcmp( other->ati_obj->type, "player" ) )
	{
		mon_hit_target = other;
		return true;
	}
	return false;
}

static void MonsterExecuteAttack( at_monster_t *mon, ati_t *target )
{
	vec3d_t target_pos;
	if ( !target || !MonsterGetTargetOrigin( target, target_pos ) )
		return;

	if ( mon->style == monsterStyle_trooper )
	{
		// 4-pellet mid-range scatter burst
		vec3d_t fwd, right, up, up_ref = { 0, 1, 0 };
		int i, hits = 0;
		vec3d_t hit_pt;

		MonsterEmitGfx( mon->origin, gfxStyle_shotgun_fire );

		Vec3dSub( fwd, target_pos, mon->origin );
		fwd[1] -= 8.0f;
		Vec3dUnify( fwd );
		Vec3dCrossProduct( right, fwd, up_ref );
		if ( Vec3dLen( right ) < 0.01f ) Vec3dInit( right, 1, 0, 0 ); else Vec3dUnify( right );
		Vec3dCrossProduct( up, right, fwd );
		Vec3dUnify( up );

		for ( i = 0; i < 4; i++ )
		{
			fp_t sx = ( ( ( rand() % 2001 ) / 1000.0f ) - 1.0f ) * 0.095f;
			fp_t sy = ( ( ( rand() % 2001 ) / 1000.0f ) - 1.0f ) * 0.065f;
			vec3d_t pdir, seg_org;
			fp_t traveled = 0.0f;

			Vec3dCopy( pdir, fwd );
			Vec3dMA( pdir, sx, right, pdir );
			Vec3dMA( pdir, sy, up, pdir );
			Vec3dUnify( pdir );
			Vec3dCopy( seg_org, mon->origin );

			while ( traveled < 900.0f )
			{
				fp_t step = ( 900.0f - traveled < 256.0f ) ? ( 900.0f - traveled ) : 256.0f;
				fp_t u_wall = L_TraceClipLineMove( seg_org, pdir, step );
				mon_hit_target = NULL;
				fp_t u_obj = L_CollideMapClipLine( &mon->atif, seg_org, pdir, step, MonsterHitscanCheck );

				if ( mon_hit_target && u_obj >= 0.0f && u_obj < u_wall && u_obj < 0.99f )
				{
					Vec3dMA( hit_pt, u_obj * step, pdir, seg_org );
					hits++;
					MonsterEmitGfx( hit_pt, gfxStyle_shotgun_blood );
					break;
				}
				else if ( u_wall < 0.99f )
				{
					vec3d_t wpos;
					Vec3dMA( wpos, u_wall * step - 4.0f, pdir, seg_org );
					MonsterEmitGfx( wpos, gfxStyle_shotgun_hit );
					break;
				}
				Vec3dMA( seg_org, step, pdir, seg_org );
				traveled += step;
			}
		}

		if ( hits > 0 && target->ftbl->Hurt )
		{
			vec3d_t kill_org;
			Vec3dMA( kill_org, -20.0f, fwd, hit_pt );
			target->ftbl->Hurt( target, &mon->atif, kill_org, 18.0f + 7.0f * (fp_t)hits );
		}
	}
	else if ( mon->style == monsterStyle_berserker )
	{
		vec3d_t d;
		Vec3dSub( d, target_pos, mon->origin );
		if ( Vec3dLen( d ) < 125.0f && MonsterHasLOS( mon->origin, target_pos ) )
		{
			if ( target->ftbl->Hurt )
			{
				target->ftbl->Hurt( target, &mon->atif, mon->origin, 42.0f );
			}
			MonsterEmitGfx( target_pos, gfxStyle_chainsaw_hit );
		}
	}
	else if ( mon->style == monsterStyle_heavy )
	{
		MonsterFireProjectile( mon, target_pos, 680.0f, 55.0f );
	}
	else if ( mon->style == monsterStyle_imp )
	{
		MonsterEmitGfx( mon->origin, gfxStyle_imp_fire );
		MonsterFireProjectile( mon, target_pos, 620.0f, 45.0f );
	}
}

/*
  ==============================
  InitMonsterFromClass
  ==============================
*/
static void InitMonsterFromClass( at_monster_t *mon, hobj_t *obj )
{
	hpair_t *pair;
	vec3d_t dir = { 0.0f, 0.0f, 1.0f };

	EasyFindVec3d( mon->origin, obj, "origin" );
	Vec3dCopy( mon->pos_move, mon->origin );

	pair = FindHPair( obj, "dir" );
	if ( pair )
		HPairCastToVec3d_safe( dir, pair );
	mon->lon = atan2f( dir[0], dir[2] ) * ( 180.0f / (fp_t)M_PI );
	mon->target_lon = mon->lon;
	mon->steer_lon = mon->lon;

	mon->ambush = false;
	pair = FindHPair( obj, "ambush" );
	if ( pair )
	{
		int v = 0;
		HPairCastToInt_safe( &v, pair );
		mon->ambush = ( v != 0 ) ? true : false;
	}

	mon->style = monsterStyle_trooper;
	pair = FindHPair( obj, "style" );
	if ( pair )
	{
		if ( !strcmp( pair->value, "berserker" ) )
			mon->style = monsterStyle_berserker;
		else if ( !strcmp( pair->value, "heavy" ) )
			mon->style = monsterStyle_heavy;
		else if ( !strcmp( pair->value, "imp" ) )
			mon->style = monsterStyle_imp;
		else
			mon->style = monsterStyle_trooper;
	}

	// Class tuning table
	switch ( mon->style )
	{
	case monsterStyle_berserker:
		mon->max_health = 125;
		mon->move_speed = 220.0f;
		mon->attack_range = 105.0f;
		mon->min_range = 0.0f;
		mon->windup_ms = 240;
		mon->cooldown_ms = 550;
		mon->pain_chance = 50;
		mon->flying = false;
		Vec3dInit( mon->rel_min, -22.0f, -64.0f, -22.0f );
		Vec3dInit( mon->rel_max,  22.0f,  16.0f,  22.0f );
		break;
	case monsterStyle_heavy:
		mon->max_health = 240;
		mon->move_speed = 108.0f;
		mon->attack_range = 860.0f;
		mon->min_range = 180.0f;
		mon->windup_ms = 550;
		mon->cooldown_ms = 2100;
		mon->pain_chance = 35;
		mon->flying = false;
		Vec3dInit( mon->rel_min, -26.0f, -64.0f, -26.0f );
		Vec3dInit( mon->rel_max,  26.0f,  22.0f,  26.0f );
		break;
	case monsterStyle_imp:
		mon->max_health = 110;
		mon->move_speed = 145.0f;
		mon->attack_range = 780.0f;
		mon->min_range = 160.0f;
		mon->windup_ms = 450;
		mon->cooldown_ms = 1650;
		mon->pain_chance = 65;
		mon->flying = true;
		Vec3dInit( mon->rel_min, -24.0f, -24.0f, -24.0f );
		Vec3dInit( mon->rel_max,  24.0f,  24.0f,  24.0f );
		break;
	default: // trooper
		mon->max_health = 85;
		mon->move_speed = 150.0f;
		mon->attack_range = 680.0f;
		mon->min_range = 140.0f;
		mon->windup_ms = 350;
		mon->cooldown_ms = 1350;
		mon->pain_chance = 75;
		mon->flying = false;
		Vec3dInit( mon->rel_min, -22.0f, -64.0f, -22.0f );
		Vec3dInit( mon->rel_max,  22.0f,  16.0f,  22.0f );
		break;
	}

	mon->health = mon->max_health;
	mon->ai_state = monAI_idle;
	mon->is_gibbed = false;
	mon->id_target = UNIQUE_INVALIDE;
	mon->has_last_seen = false;
	Vec3dInit( mon->velocity, 0, 0, 0 );

	// Gently snap grounded monsters onto the floor below their spawn point
	if ( !mon->flying )
	{
		vec3d_t down, clip_pos, clip_norm;
		Vec3dCopy( down, mon->origin );
		down[1] -= 96.0f;
		fp_t sc = L_TraceClipBoundBoxMove( mon->rel_min, mon->rel_max, mon->origin, down, clip_pos, clip_norm );
		if ( sc >= 0.0f && sc < 1.0f && clip_norm[1] > 0.7f )
		{
			Vec3dCopy( mon->origin, clip_pos );
			Vec3dCopy( mon->pos_move, clip_pos );
			mon->is_ground = true;
			mon->is_walking = true;
			Vec3dCopy( mon->ground_norm, clip_norm );
		}
	}
}

/*
  ==============================
  RunMonster
  ==============================
*/
static void RunMonster( ati_t *atif, atiRun run )
{
	at_monster_t *mon = ADDR_OF_BASE( at_monster_t, atif, atif );

	if ( run == atiRun_think1 )
	{
		if ( atif->frame_count == 0 )
		{
			InitMonsterFromClass( mon, atif->ati_obj );
			L_AtiRegisterId( atif );
		}

		fp_t want_speed = 0.0f;
		fp_t move_lon = mon->lon;
		vec3d_t fly_goal;
		Vec3dCopy( fly_goal, mon->origin );

		if ( mon->ai_state == monAI_idle )
		{
			if ( sv_time >= mon->time_next_los )
			{
				ati_t *seen = MonsterScanForPlayer( mon, true );
				if ( seen )
				{
					MonsterWake( mon, seen );
				}
				mon->time_next_los = sv_time + 220;
			}
		}
		else if ( mon->ai_state == monAI_pain )
		{
			if ( sv_time >= mon->time_state_end )
			{
				mon->ai_state = monAI_chase;
			}
		}
		else if ( mon->ai_state == monAI_windup )
		{
			ati_t *target = L_AtiSearchById( mon->id_target );
			vec3d_t tpos;
			if ( target && MonsterGetTargetOrigin( target, tpos ) )
			{
				vec3d_t d;
				Vec3dSub( d, tpos, mon->origin );
				fp_t aim_lon = atan2f( d[0], d[2] ) * ( 180.0f / (fp_t)M_PI );
				fp_t diff = MonNormAngle( aim_lon - mon->lon );
				fp_t max_turn = 360.0f * sv_delta_sec;
				if ( diff > max_turn ) diff = max_turn;
				if ( diff < -max_turn ) diff = -max_turn;
				mon->lon = MonNormAngle( mon->lon + diff );

				if ( mon->style == monsterStyle_berserker )
				{
					want_speed = 90.0f;
					move_lon = mon->lon;
				}
			}

			if ( sv_time >= mon->time_state_end )
			{
				MonsterExecuteAttack( mon, target );
				mon->time_attack_anim = sv_time + 320;
				mon->time_next_attack = sv_time + mon->cooldown_ms + ( rand() % 350 );
				mon->ai_state = monAI_chase;
			}
		}
		else if ( mon->ai_state == monAI_chase )
		{
			ati_t *target = L_AtiSearchById( mon->id_target );
			if ( !target )
			{
				target = MonsterScanForPlayer( mon, false );
				mon->id_target = target ? target->id : UNIQUE_INVALIDE;
			}

			vec3d_t tpos;
			if ( target && MonsterGetTargetOrigin( target, tpos ) )
			{
				vec3d_t d;
				Vec3dSub( d, tpos, mon->origin );
				fp_t dist = Vec3dLen( d );
				if ( sv_time >= mon->time_next_los )
				{
					mon->cached_los = MonsterHasLOS( mon->origin, tpos );
					mon->time_next_los = sv_time + 150;
				}
				bool_t has_los = mon->cached_los;

				if ( has_los )
				{
					Vec3dCopy( mon->last_seen_pos, tpos );
					mon->has_last_seen = true;

					// Enter telegraphed windup if in range & ready
					if ( dist <= mon->attack_range && sv_time >= mon->time_next_attack )
					{
						mon->ai_state = monAI_windup;
						mon->time_state_end = sv_time + mon->windup_ms;
					}
				}

				if ( mon->ai_state == monAI_chase && mon->has_last_seen )
				{
					vec3d_t gd;
					Vec3dSub( gd, mon->last_seen_pos, mon->origin );
					fp_t gdist = Vec3dLen( gd );
					fp_t desired_lon = atan2f( gd[0], gd[2] ) * ( 180.0f / (fp_t)M_PI );

					if ( mon->flying )
					{
						Vec3dCopy( fly_goal, mon->last_seen_pos );
						if ( has_los && dist < mon->min_range )
							want_speed = 0.0f;
						else if ( gdist > 48.0f )
							want_speed = mon->move_speed;
						mon->steer_lon = desired_lon;
					}
					else
					{
						if ( sv_time >= mon->time_next_steer )
						{
							static const fp_t offsets[7] = { 0.0f, 35.0f, -35.0f, 75.0f, -75.0f, 125.0f, -125.0f };
							fp_t best_score = -10.0f;
							fp_t best_ang = desired_lon;
							int i;
							for ( i = 0; i < 7; i++ )
							{
								fp_t cand = MonNormAngle( desired_lon + offsets[i] );
								fp_t clear = MonsterProbeDir( mon, cand, 88.0f );
								fp_t score = clear - fabsf( offsets[i] ) / 260.0f;
								if ( score > best_score )
								{
									best_score = score;
									best_ang = cand;
								}
							}
							mon->steer_lon = best_ang;
							mon->time_next_steer = sv_time + 280;
						}

						if ( has_los && dist < mon->min_range )
						{
							// Hold standoff distance and face player
							want_speed = 0.0f;
						}
						else if ( gdist > 44.0f )
						{
							want_speed = mon->move_speed;
							move_lon = mon->steer_lon;
						}
					}

					// Turn smoothly toward target (or steer heading)
					fp_t face_lon = has_los ? desired_lon : mon->steer_lon;
					fp_t diff = MonNormAngle( face_lon - mon->lon );
					fp_t max_turn = 260.0f * sv_delta_sec;
					if ( diff > max_turn ) diff = max_turn;
					if ( diff < -max_turn ) diff = -max_turn;
					mon->lon = MonNormAngle( mon->lon + diff );
				}
			}
			else
			{
				mon->ai_state = monAI_idle;
			}
		}

		// Apply physics
		if ( mon->flying )
			MonsterMoveFlying( mon, fly_goal, want_speed );
		else
			MonsterMoveGrounded( mon, want_speed, move_lon );

		// Environmental hazard check (lava / slime damages monsters knocked into pits)
		if ( mon->ai_state != monAI_dead )
		{
			vec3d_t		bb_min, bb_max;
			g_hazard_info_t	hinfo;

			Vec3dAdd( bb_min, mon->pos_move, mon->rel_min );
			Vec3dAdd( bb_max, mon->pos_move, mon->rel_max );
			g_api.Map_TestHazard( bb_min, bb_max, &hinfo );

			if ( hinfo.drag < 1.0f && !mon->flying )
			{
				mon->velocity[0] *= hinfo.drag;
				mon->velocity[2] *= hinfo.drag;
			}

			if ( hinfo.damage > 0.0f &&
			     ( mon->time_last_hazard_dmg == 0 ||
			       ( sv_time - mon->time_last_hazard_dmg ) >= (msec_t)hinfo.damage_interval ) )
			{
				int hurt = (int)( hinfo.damage + 0.5f );
				vec3d_t fx_pos;

				mon->time_last_hazard_dmg = sv_time;
				mon->time_last_hurt = sv_time;
				mon->health -= hurt;

				Vec3dCopy( fx_pos, mon->pos_move );
				fx_pos[1] += mon->rel_min[1] + 10.0f;
				MonsterEmitGfx( fx_pos,
					( hinfo.type == hazardType_lava ) ? gfxStyle_hazard_lava : gfxStyle_hazard_slime );

				if ( mon->health <= 0 )
				{
					mon->ai_state = monAI_dead;
					mon->is_gibbed = false;
					mon->health = 0;
					if ( !mon->flying )
					{
						Vec3dInit( mon->rel_min, -22.0f, -24.0f, -22.0f );
						Vec3dInit( mon->rel_max,  22.0f,  24.0f,  22.0f );
					}
					MonsterEmitGfx( mon->pos_move, gfxStyle_monster_death );
				}
			}
		}

		// Only living monsters occupy the collide map (corpses don't block shots)
		if ( mon->ai_state != monAI_dead )
		{
			L_CollideMapAddAtiWithRelBoundBox( atif, mon->pos_move, mon->rel_min, mon->rel_max );
		}
	}
	else if ( run == atiRun_think2 )
	{
		// Compute animation/visual state flags
		int flags = monsterMove_idle;
		if ( mon->ai_state == monAI_dead )
		{
			flags = monsterMove_dead;
			if ( mon->is_gibbed )
				flags |= monsterMove_gibbed;
		}
		else if ( mon->ai_state == monAI_pain )
		{
			flags = monsterMove_pain;
		}
		else if ( mon->ai_state == monAI_windup )
		{
			flags = monsterMove_windup;
		}
		else
		{
			fp_t dx = mon->pos_move[0] - mon->origin[0];
			fp_t dz = mon->pos_move[2] - mon->origin[2];
			if ( dx * dx + dz * dz > 0.25f )
				flags |= monsterMove_walk;
			if ( sv_time < mon->time_attack_anim )
				flags |= monsterMove_attack;
		}
		mon->move_flags = flags;

		bool_t full_sync = ( atif->frame_count == 0 ) || ( ( ( atif->frame_count + atif->id ) & 31 ) == 0 );
		if ( full_sync )
		{
			byte_iter_t frm;

			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_typeinfo_monster );
			PackFrame_End( bi_out, &frm );

			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_style );
			ByteIter_Packi( &frm, mon->style );
			PackFrame_End( bi_out, &frm );
		}

		// Smooth position IPO
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_ipo );
			ByteIter_Pack3fv( &frm, mon->origin );
			ByteIter_Pack3fv( &frm, mon->pos_move );
			PackFrame_End( bi_out, &frm );
		}

		// Facing yaw
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_angles );
			ByteIter_Packf( &frm, mon->lon );
			ByteIter_Packf( &frm, 0.0f );
			ByteIter_Packf( &frm, 0.0f );
			PackFrame_End( bi_out, &frm );
		}

		// Move/anim state flags
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_move );
			ByteIter_Packi( &frm, mon->move_flags );
			PackFrame_End( bi_out, &frm );
		}

		Vec3dCopy( mon->origin, mon->pos_move );
		atif->frame_count++;
	}
}

/*
  ==============================
  HurtMonster
  ==============================
*/
static void HurtMonster( ati_t *self, ati_t *other, vec3d_t kill_center, fp_t destruction )
{
	at_monster_t *mon = ADDR_OF_BASE( at_monster_t, atif, self );
	vec3d_t shock_vec;
	fp_t dist;
	int hurt;

	if ( mon->ai_state == monAI_dead )
		return;

	Vec3dSub( shock_vec, mon->origin, kill_center );
	dist = Vec3dLen( shock_vec );
	if ( dist > 0.001f )
		Vec3dScale( shock_vec, 1.0f / dist, shock_vec );
	else
		Vec3dInit( shock_vec, 0.0f, 1.0f, 0.0f );

	hurt = (int)( destruction - dist );
	if ( hurt < 0 ) hurt = 0;
	hurt += 5;

	// Respect attacker's Quad Damage (4x!)
	if ( other && other->ftbl->Geti && other->ati_obj && !strcmp( other->ati_obj->type, "player" ) )
	{
		if ( other->ftbl->Geti( other, atiP_quad_active ) )
		{
			hurt *= 4;
		}
	}

	// Knockback
	Vec3dMA( mon->velocity, 180.0f, shock_vec, mon->velocity );
	if ( !mon->flying && mon->velocity[1] < 90.0f )
		mon->velocity[1] = 90.0f;
	mon->time_last_hurt = sv_time;

	// Wake up immediately when shot!
	if ( mon->ai_state == monAI_idle )
	{
		MonsterWake( mon, other );
	}
	else if ( other && other->ati_obj && !strcmp( other->ati_obj->type, "player" ) )
	{
		mon->id_target = other->id;
	}

	mon->health -= hurt;

	if ( mon->health <= 0 )
	{
		mon->ai_state = monAI_dead;
		mon->is_gibbed = ( hurt > 42 || mon->health < -30 ) ? true : false;
		mon->health = 0;

		if ( !mon->flying )
		{
			Vec3dInit( mon->rel_min, -22.0f, -24.0f, -22.0f );
			Vec3dInit( mon->rel_max,  22.0f,  24.0f,  22.0f );
		}

		// Award frag to killer
		if ( other && other != self && other->ftbl->Seti )
		{
			other->ftbl->Seti( other, atiP_fragadd, 1 );
		}

		MonsterEmitGfx( mon->origin, gfxStyle_monster_death );
		return;
	}

	// Pain stagger chance (can interrupt attack windup!)
	if ( ( rand() % 100 ) < mon->pain_chance )
	{
		mon->ai_state = monAI_pain;
		mon->time_state_end = sv_time + 280;
		MonsterEmitGfx( mon->origin, gfxStyle_monster_pain );
	}
}

static void Get3fvMonster( ati_t *self, atiP param, fp_t fv[3] )
{
	at_monster_t *mon = ADDR_OF_BASE( at_monster_t, atif, self );
	switch ( param )
	{
	case atiP_origin3fv:
		Vec3dCopy( fv, mon->origin );
		break;
	case atiP_velocity3fv:
		Vec3dCopy( fv, mon->velocity );
		break;
	default:
		__error( "param = %d\n", param );
	}
}

static const char * ComMonster( ati_t *atif, const char *in )
{
	return "ok";
}

static void DestroyMonster( ati_t *atif )
{
	at_monster_t *mon = ADDR_OF_BASE( at_monster_t, atif, atif );
	L_AtiUnregisterId( atif );
	DeepDestroyClass( atif->ati_obj );
	FREE( mon );
}

/*
  ==================================================
  ATI_CreateMonster
  ==================================================
*/
static bool_t		ftbl_valid = false;
static ati_ftbl_t	ftbl;

ati_t * ATI_CreateMonster( hobj_t *monster_obj )
{
	at_monster_t *mon;

	if ( strcmp( monster_obj->type, "monster" ) )
		__error( "monster_obj is not of type 'monster'\n" );

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, ati_ftbl_t );

		ftbl.Destroy = DestroyMonster;
		ftbl.Com = ComMonster;
		ftbl.Run = RunMonster;
		ftbl.Hurt = HurtMonster;
		ftbl.Get3fv = Get3fvMonster;
	}

	mon = NEWTYPE( at_monster_t );
	mon->atif.ftbl = &ftbl;
	mon->atif.id = StringToUnique( monster_obj->name );
	mon->atif.ati_obj = monster_obj;
	mon->atif.frame_count = 0;

	return &mon->atif;
}
