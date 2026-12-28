/* 
 * 3dyne Legacy Engine GPL Source Code
 * 
 * Copyright (C) 1996-2012 Matthias C. Berger & Simon Berger.
 * 
 * This file is part of the 3dyne Legacy Engine GPL Source Code ("3dyne Legacy
 * Engine Source Code").
 *   
 * 3dyne Legacy Engine Source Code is free software: you can redistribute it
 * and/or modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, either version 3 of the License,
 * or (at your option) any later version.
 * 
 * 3dyne Legacy Engine Source Code is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General
 * Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License along with
 * 3dyne Legacy Engine Source Code.  If not, see
 * <http://www.gnu.org/licenses/>.
 * 
 * In addition, the 3dyne Legacy Engine Source Code is also subject to certain
 * additional terms. You should have received a copy of these additional terms
 * immediately following the terms and conditions of the GNU General Public
 * License which accompanied the 3dyne Legacy Engine Source Code.
 * 
 * Contributors:
 *     Matthias C. Berger (mcb77@gmx.de) - initial API and implementation
 *     Simon Berger (simberger@gmail.com) - initial API and implementation
 */



// at_player.c

#include "sv_state.h"

#include "l_head.h"
#include "l_defs.h"

#include "s_mem.h"
#include "lib_hobj.h"
#include "shock.h"

#include "events.h"

#define SV_PLAYER_NICKNAME_SIZE		( 32 )

typedef struct at_player_s
{
	ati_t		atif;

	char		nickname[SV_PLAYER_NICKNAME_SIZE];

	// private data
	vec3d_t		origin;
	vec3d_t		dir;	// view direction

	vec3d_t		rel_min;
	vec3d_t		rel_max;

	// event
	bool_t		ev_valid;
	fp_t		ev_lon, ev_lat, ev_speed;
	fp_t		ev_strafespeed;
	int		ev_shoot, ev_use, ev_jump, ev_weapon;

	// current
	fp_t		lon, lat, speed, strafespeed;

	fp_t		phi, theta;

	vec3d_t		vec_forward;
	vec3d_t		vec_right;

	fp_t		scale_forward;
	fp_t		scale_right;
	
	//
	// physic
	//
	move_volume_t	move_vol;

	vec3d_t		velocity;

	bool_t		is_dead;
	bool_t		is_ground;	// PlayerCheckGround found a surface
	bool_t		is_walking;	// if is_ground, the surface is not too steep
	vec3d_t		ground_norm;	// normal of ground surface

	hazardType	hazard_type;	// current liquid/hazard volume (lava/slime/water)
	fp_t		hazard_drag;	// movement speed multiplier from material.hobj
	msec_t		time_last_hazard_dmg;

	vec3d_t		pos_move;	// position to move to after physic
	
	// 
	vec3d_t			delta;


	// player at work
	msec_t		time_last_shoot;
	msec_t		time_last_jump;
	msec_t		time_last_hurt;
	msec_t		time_last_dead;
	bool_t		is_tribaldead;

	// set by PlayerCheckMove
	playerMove	move;

	// player health, armor, powerups, ammo, keys
	int		health;
	int		numfrag;
	int		armor;
	int		keys;
	int		ammo_rockets;
	int		ammo_shells;
	msec_t		quad_until;
	msec_t		time_overheal_decay;
	msec_t		time_door_msg;
	int		last_pickup_style;
	int		pickup_seq;

	// bot AI (active for dummy players that never receive client input)
	bool_t		has_human_input;
	bool_t		bot_init;
	int		bot_weapon;	// 0 = rlaunch, 1 = shotgun, 2 = chainsaw
	fp_t		bot_lon;
	fp_t		bot_target_lon;
	msec_t		bot_next_decide;
	msec_t		bot_next_jump;
	msec_t		bot_stuck_check;
	msec_t		bot_next_fire;
	msec_t		bot_next_strafe;
	int		bot_strafe_dir;
	vec3d_t		bot_last_pos;

} at_player_t;

/*
  ==================================================
  player modified by event

  ==================================================
*/
static void PlayerEmitPickupGfx( vec3d_t origin, gfxStyle gfx );

static void PlayerSampleHazard( at_player_t *player, g_hazard_info_t *out )
{
	vec3d_t		bb_min, bb_max;

	Vec3dAdd( bb_min, player->pos_move, player->rel_min );
	Vec3dAdd( bb_max, player->pos_move, player->rel_max );
	g_api.Map_TestHazard( bb_min, bb_max, out );
	player->hazard_type = out->type;
	player->hazard_drag = out->drag;
}

static void PlayerApplyHazardDamage( at_player_t *player )
{
	g_hazard_info_t	hinfo;

	PlayerSampleHazard( player, &hinfo );
	if ( player->is_dead || hinfo.damage <= 0.0f )
		return;

	if ( player->time_last_hazard_dmg != 0 &&
	     ( sv_time - player->time_last_hazard_dmg ) < (msec_t)hinfo.damage_interval )
	{
		return;
	}

	player->time_last_hazard_dmg = sv_time;

	int hurt = (int)( hinfo.damage + 0.5f );
	if ( hurt < 1 )
		hurt = 1;

	// Armor absorbs 40% of environmental hazard damage
	if ( player->armor > 0 )
	{
		int saved = ( hurt * 2 ) / 5;
		if ( saved > player->armor )
			saved = player->armor;
		player->armor -= saved;
		hurt -= saved;
		if ( hurt < 1 )
			hurt = 1;
	}

	player->health -= hurt;
	player->time_last_hurt = sv_time;

	{
		vec3d_t fx_pos;
		Vec3dCopy( fx_pos, player->pos_move );
		fx_pos[1] += player->rel_min[1] + 10.0f;
		PlayerEmitPickupGfx( fx_pos,
			( hinfo.type == hazardType_lava ) ? gfxStyle_hazard_lava : gfxStyle_hazard_slime );
	}

	// Small involuntary "hot-foot" hop in molten lava
	if ( hinfo.type == hazardType_lava && player->velocity[1] < 95.0f )
	{
		player->velocity[1] = 95.0f;
	}

	if ( player->health <= 0 )
	{
		vec3d_t		rel_min = { -24, -24, -24 };
		vec3d_t		rel_max = { 24, 24, 24 };

		player->health = 0;
		player->is_dead = true;
		player->time_last_dead = sv_time;
		Vec3dCopy( player->rel_min, rel_min );
		Vec3dCopy( player->rel_max, rel_max );
		L_MoveVolumeSetRelativeBoundBox( &player->move_vol, rel_min, rel_max );
	}
}

static void PlayerCheckGround( at_player_t *player )
{
	vec3d_t		v;

	fp_t		scale;
	vec3d_t		clip_pos;
	vec3d_t		clip_norm;

	Vec3dCopy( v, player->pos_move );

	// trace down (snap onto walkable surface within 4 units so players/bots don't hover)
	v[1] -= 4.0;

	scale = L_TraceClipBoundBoxMove( player->rel_min, player->rel_max, player->pos_move, v, clip_pos, clip_norm );


	if ( scale == 1.0 )
	{
//		printf( "is_falling\n" );
		player->is_ground = false;
		player->is_walking = false;
	}	
	else if ( scale >= 0.0 )
	{
//		printf( "is_ground\n" );

		if ( player->velocity[1] > 0 )
		{
			player->is_ground = false;
			player->is_walking = false;
			return;
		}

		player->is_ground = true;
		Vec3dCopy( player->ground_norm, clip_norm );

		if ( clip_norm[1] > 0.7 )
		{
//			printf( "can_walk\n" );
			player->is_walking = true;
			Vec3dCopy( player->pos_move, clip_pos );
		}
		else
		{
			player->is_walking = false;
		}
	}
}

void PlayerFriction( at_player_t *player )
{
	fp_t	dt_scale = sv_delta_sec / 0.1f;

	if ( player->is_dead )
	{
			fp_t	damp = powf( 0.7f, dt_scale );
			player->velocity[0] *= damp;
			player->velocity[2] *= damp;		
	}

	if ( player->is_ground )
	{
		if ( player->is_walking )		
		{
			fp_t	damp = powf( 0.7f, dt_scale );
			player->velocity[0] *= damp;
			player->velocity[2] *= damp;
		}
	} 
	else
	{
		fp_t	damp = powf( 0.9f, dt_scale );
		player->velocity[0] *= damp;
		player->velocity[2] *= damp;
	}
      
}

void PlayerAccelerate_test( vec3d_t velocity, vec3d_t accel_dir, fp_t accel, fp_t accel_time )
{
	vec3d_t		vel_dir;

	Vec3dCopy( vel_dir, velocity );
	Vec3dUnify( vel_dir );	
	/*dot =*/ Vec3dDotProduct( vel_dir, accel_dir ); // FIXME: remove, there should be no side effects!?

// 	extra = (2-dot);
	

	Vec3dMA( velocity, accel*accel_time, accel_dir, velocity );

//	vel_scale = Vec3dLen( velocity );
//	Vec3dScale( velocity, vel_scale, accel_dir );

//

}

void PlayerAccelerate( at_player_t *player, vec3d_t dir, fp_t speed, fp_t accel )
{
#if 0
	vec3d_t		vel;
	vec3d_t		delta;

	Vec3dScale( vel, speed, dir );
	Vec3dSub( delta, vel, player->velocity  );

	Vec3dMA( player->velocity, accel, delta, player->velocity );
#else
//	printf( "velocity: %f\n", Vec3dLen( player->velocity ) );
//	PlayerAccelerate_test( player->velocity, dir, speed, sv_delta_sec );
	
	if ( 1 )
	{
		int                     i;                                                 
		float           addspeed, accelspeed, currentspeed;                        
		
//		static vec3d_t vel={0,0,0};
	   

//		printf( "speed: %f\n", speed );

		currentspeed = Vec3dDotProduct (player->velocity, dir);                     
		addspeed = speed - currentspeed;                                       
		if (addspeed <= 0) {  
//			printf( " =============================> old: " );
//			Vec3dPrint( player->velocity );
			return;                                                            
		}                                                                          
		accelspeed = accel*sv_delta_sec*speed;                                
		if (accelspeed > addspeed) {                                               
			accelspeed = addspeed;                                             
		}                                                                          
		
		for (i=0 ; i<3 ; i++) {                                                    
			player->velocity[i] += accelspeed*dir[i];                      
		} 		
	}
#endif
}

void PlayerDeadMove( at_player_t *player )
{
	PlayerFriction( player );

  	player->velocity[1] += -640.0 * sv_delta_sec;

	if ( player->is_ground )
	{
		L_ClipVelocity( player->velocity, player->velocity, player->ground_norm );
	}
	L_VelocityMove( player->rel_min, player->rel_max, player->pos_move, player->velocity, sv_delta_sec );

}


void PlayerAirMove( at_player_t *player )
{
//	printf( "air_move\n" );

//  	player->velocity[0] = 0.0;
//  	player->velocity[1] = -64.0;
//	player->velocity[2] = 0.0;


	PlayerFriction( player );

	PlayerAccelerate( player, player->vec_forward, player->scale_forward, 3.0 );

  	player->velocity[1] += -640.0 * sv_delta_sec;

	// fall out of the level
	if ( player->velocity[1] < -1000.0 )
	{
		player->health = 0;
		player->is_dead = true;
		player->time_last_dead = sv_time;
		return;
	}

	if ( player->is_ground )
	{
		L_ClipVelocity( player->velocity, player->velocity, player->ground_norm );
	}
	L_VelocityMove( player->rel_min, player->rel_max, player->pos_move, player->velocity, sv_delta_sec );

}

static bool_t PlayerCheckJump( at_player_t *player )
{
	if ( !player->ev_jump )
	{
		return false;
	}

	player->time_last_jump = sv_time;

	player->velocity[1] = 280.0;

	player->is_ground = false;
	player->is_walking = false;

	return true;
}

static bool_t PlayerCheckShock( at_player_t *player )
{
	if ( sv_time - player->time_last_hurt >= 500 )
	{
		return false;
	}
	
	// velocity is set by PlayerHurt

	player->is_ground = false;
	player->is_walking = false;

	return true;
}

static void PlayerWalkMove( at_player_t *player )
{
	vec3d_t		vec_move;

	if ( !player->is_ground )
		return;
//	printf( "walk_move\n" );
       
	if ( PlayerCheckJump( player ) )	     
	{
		PlayerAirMove( player );
		return;
	}

	if ( PlayerCheckShock( player ) )
	{
		PlayerAirMove( player );
		return;
	}

	PlayerFriction( player );
	
	{
		vec3d_t		v;
		fp_t		speed;

		Vec3dScale( v, player->scale_forward, player->vec_forward );
		Vec3dMA( v, player->scale_right, player->vec_right, v );

		speed = Vec3dLen( v ) * player->hazard_drag;
		Vec3dUnify( v );
		PlayerAccelerate( player, v, speed, 640.0 );
//	PlayerAccelerate( player, player->vec_forward, player->scale_forward*1.0, 640.0 );
	}

	L_ClipVelocity( player->velocity, player->velocity, player->ground_norm );

	{
		vec3d_t		pos_old;
		vec3d_t		vel_old;
		vec3d_t		first_try;
		vec3d_t		first_vel;

		fp_t		scale;
		vec3d_t		clip_pos;
		vec3d_t		clip_norm;
		
		vec3d_t		v;

		//
		// try a straight move
		//

		Vec3dCopy( pos_old, player->pos_move );
	     
//		vec_move[1] -= 256.0;
		Vec3dCopy( vel_old, player->velocity );
	       

//		printf( "first move: " );
//		Vec3dPrint( player->pos_move );
		if ( L_VelocityMove( player->rel_min, player->rel_max, player->pos_move, player->velocity, sv_delta_sec ) )
		{
//			printf( "first move successed\n" );
			return;
		}

//		printf( " ########################## micro jump ######################\n" );
//		return;


		Vec3dCopy( first_try, player->pos_move );
		Vec3dCopy( first_vel, player->velocity );
		Vec3dCopy( vec_move, vel_old );
		
		Vec3dCopy( player->pos_move, pos_old );
		Vec3dCopy( player->velocity, vel_old );
		Vec3dCopy( v, player->pos_move);
		v[1] += 24.0;
//		printf( "micro_jump_from: " );
//		Vec3dPrint( player->pos_move );

		scale = L_TraceClipBoundBoxMove( player->rel_min, player->rel_max, player->pos_move, v, clip_pos, clip_norm );
		Vec3dCopy( player->pos_move, clip_pos );
//		printf( "micro_jump_clip: " );
//		Vec3dPrint( player->pos_move );

//		printf( "micro_jump_scale: %f\n", scale );

		if ( scale < 1.0 )
		{
//			printf( "micro_jump failed\n" );
			Vec3dCopy( player->pos_move, first_try );
			Vec3dCopy( player->velocity, first_vel );
			return;
		}

		if ( !L_VelocityMove( player->rel_min, player->rel_max, player->pos_move, player->velocity, sv_delta_sec ) )
		{
//			printf( "second move clip !\n" );
		}

		Vec3dCopy( v, player->pos_move );
		v[1] -= 24.0;
		scale = L_TraceClipBoundBoxMove( player->rel_min, player->rel_max, player->pos_move, v, clip_pos, clip_norm );

		Vec3dCopy( player->pos_move, clip_pos );		

//		printf( "micro_fall_scale: %f ", scale );
//		Vec3dPrint( clip_norm );

//		printf( "micro_jump_to: " );
//		Vec3dPrint( player->pos_move );		
//

	}


	L_MoveVolumeSetFromPos( &player->move_vol, player->origin );
	L_MoveVolumeSetToPos( &player->move_vol, player->pos_move );
}



void ModifyPlayer( at_player_t *player )
{
	vec3d_t		old_origin;
// 	fp_t		old_lat;
// 	fp_t		old_lon;
	
	Vec3dCopy( old_origin, player->origin );
// 	old_lat = player->lat;
// 	old_lon = player->lon;

	

	if ( player->ev_speed == 0.0 && fabs( player->speed ) < 0.5 )
	{
		player->speed = 0.0;	
	}
	else if ( fabs( player->ev_speed - player->speed ) < 0.5 )
	{
		player->speed = player->ev_speed;
	}
	else
	{
		player->speed += (player->ev_speed - player->speed ) * 0.2 ;
	}

	if ( player->ev_strafespeed == 0.0 && fabs( player->strafespeed ) < 0.5 )
	{
		player->strafespeed = 0.0;	
	}
	else if ( fabs( player->ev_strafespeed - player->strafespeed ) < 0.5 )
	{
		player->strafespeed = player->ev_strafespeed;
	}
	else
	{
		player->strafespeed += (player->ev_strafespeed - player->strafespeed ) * 0.2 ;
	}
	
	player->lon = player->ev_lon;
	player->lat = player->ev_lat;

	if( player->lat < -90 )
		player->lat = -90;

	if( player->lat > 90 )
		player->lat = 90;

	if( player->lon < -180 )
		player->lon += 360;

	if( player->lon > 180 )
		player->lon -= 360;

	player->phi = player->lat * ( M_PI / 180.0 );
	player->theta = player->lon * ( M_PI / 180.0 );
	
	player->dir[0] = sin( player->theta )* cos( player->phi );
	player->dir[1] = -sin( player->phi );
	player->dir[2] = cos( player->theta ) * cos( player->phi );

	player->vec_forward[0] = sin( player->theta );
	player->vec_forward[1] = 0.0;
	player->vec_forward[2] = cos( player->theta );
	
	player->vec_right[0] = sin( player->theta + M_PI/2.0 );
	player->vec_right[1] = 0.0;
	player->vec_right[2] = cos( player->theta + M_PI/2.0 );
	
	player->scale_forward = player->ev_speed;
	player->scale_right = player->ev_strafespeed;

	if ( player->scale_forward < 0.0 )
	{
		player->scale_forward = -player->scale_forward;
		Vec3dScale( player->vec_forward, -1.0, player->vec_forward );
	}

	if ( player->scale_right < 0.0 )
	{
		player->scale_right = -player->scale_right;
		Vec3dScale( player->vec_right, -1.0, player->vec_right );
	}
	
	Vec3dCopy( player->pos_move, player->origin );
	
	PlayerCheckGround( player );
	{
		g_hazard_info_t hinfo;
		PlayerSampleHazard( player, &hinfo );
	}

	if ( player->is_dead )
	{
		PlayerDeadMove( player );
		return;
	}
	
	if ( player->is_walking )
	{
		PlayerWalkMove( player );
//		printf( " remaining speed: %f\n", Vec3dLen( player->velocity ) );
	}
	else 
	{
		PlayerAirMove( player );
	}

	PlayerCheckGround( player );
	PlayerApplyHazardDamage( player );

}


/*
  ==============================
  PlayerCheckRespawn

  ==============================
*/

static void PlayerGetStartPlace( at_player_t *player )
{
	hobj_search_iterator_t	iter;
	hobj_t		*obj;
	hpair_t		*pair;

	int		num_place;
	hobj_t		*places[16];
	
	InitClassSearchIterator( &iter, sv_at_root, "*" );
	
	num_place = 0;

	// Canonical ats.hobj spawn style: obj "pos_player" "#<id>" with "vec3d" "origin" and "vec3d" "dir".
	for ( ; ( obj = SearchGetNextClass( &iter ) ) ; )
	{
		if ( !strcmp( obj->type, "pos_player" ) )
		{
			if ( num_place >= 16 )
			{
				break;
			}
			places[num_place] = obj;
			num_place++;
		}
	}

	// LEGACY COMPAT: older maps (e.g. e1m3, e1m4, sky1, test9) used
	// obj "pos" "playerstart" with "origin" and "direction" instead of "pos_player"/"dir".
	if ( num_place == 0 )
	{
		InitClassSearchIterator( &iter, sv_at_root, "*" );
		for ( ; ( obj = SearchGetNextClass( &iter ) ) ; )
		{
			if ( !strcmp( obj->type, "pos" ) && FindHPair( obj, "origin" ) )
			{
				if ( num_place >= 16 )
				{
					break;
				}
				places[num_place] = obj;
				num_place++;
			}
		}
	}

	// LEGACY COMPAT: demo/spectator-only maps (e.g. title1) have no "pos_player";
	// fall back to a non-sky "spectator" spawn so they can still be explored in single-player.
	if ( num_place == 0 )
	{
		InitClassSearchIterator( &iter, sv_at_root, "*" );
		for ( ; ( obj = SearchGetNextClass( &iter ) ) ; )
		{
			if ( !strcmp( obj->type, "spectator" ) && FindHPair( obj, "origin" ) )
			{
				hpair_t *style = FindHPair( obj, "style" );
				if ( style && !strcmp( style->value, "sky" ) )
				{
					continue;
				}
				if ( num_place >= 16 )
				{
					break;
				}
				places[num_place] = obj;
				num_place++;
			}
		}
	}

	if ( num_place == 0 )
	{
		__warning( "no 'pos_player' or 'pos' found in ats.hobj, using origin (0, 64, 0)\n" );
		Vec3dInit( player->origin, 0, 64, 0 );
		Vec3dInit( player->dir, 0, 0, 1 );
		return;
	}
	
	obj = places[rand()%num_place];
	
	__chkptr( obj );

	// Canonical key is "dir"; fall back to legacy "direction" (used by old "pos" spawns).
	pair = FindHPair( obj, "dir" );
	if ( !pair )
	{
		// LEGACY COMPAT: pre-"dir" key name ("direction")
		pair = FindHPair( obj, "direction" );
	}
	if ( pair )
	{
		HPairCastToVec3d_safe( player->dir, pair );
		if ( Vec3dLen( player->dir ) > 0.001 )
		{
			Vec3dUnify( player->dir );
		}
		else
		{
			Vec3dInit( player->dir, 0, 0, 1 );
		}
	}
	else
	{
		Vec3dInit( player->dir, 0, 0, 1 );
	}

	EasyFindVec3d( player->origin, obj, "origin" );

	//
	// jitter origin a little bit
	//
	
	player->origin[0] += ((rand()%32)-16);
	player->origin[2] += ((rand()%32)-16);
}

static bool_t PlayerCheckRespawn( at_player_t *player )
{
	if ( !player->is_dead )
	{
		return false;
	}
	
	if ( sv_time - player->time_last_dead < 1500 )
	{
		return false;
	}
/*
	if ( !player->ev_jump && !player->ev_use && !player->ev_shoot )
	{
		return false;
	}
*/
	return true;
}

/*
  ==============================
  PlayerRespawn

  ==============================
*/
static void PlayerRespawn( at_player_t *player )
{
	vec3d_t		rel_min = { -24, -64, -24 };
	vec3d_t		rel_max = { 24, 16, 24 };	

	player->ev_shoot = false;
	player->ev_jump = false;
	player->ev_use = false;

	if ( !player->has_human_input )
	{
		player->bot_weapon = rand() % 3;
		player->bot_next_fire = sv_time + 1200 + ( rand() % 800 );
	}

	player->health = 100;
	player->armor = 0;
	player->keys = 0;
	player->ammo_rockets = 20;
	player->ammo_shells = 24;
	player->quad_until = 0;
	player->time_overheal_decay = sv_time;
	player->last_pickup_style = itemStyle_none;
	player->is_dead = false;
	player->is_ground = false;
	player->is_walking = false;
	player->hazard_type = hazardType_none;
	player->hazard_drag = 1.0f;
	player->time_last_hazard_dmg = 0;
	PlayerGetStartPlace( player );
	Vec3dInit( player->velocity, 0, 0, 0 );
	
	Vec3dCopy( player->rel_min, rel_min );
	Vec3dCopy( player->rel_max, rel_max );
	
	// teleport_recv gfx
	{
		byte_iter_t	frm;
		PackFrame_Begin( bi_out, &frm );
		ByteIter_Packi( &frm, UNIQUE_INVALIDE );
		ByteIter_Packi( &frm, eventType_client_gfx_create );
		ByteIter_Packi( &frm, gfxStyle_teleport_recv );
		ByteIter_Pack3fv( &frm, player->origin );
		PackFrame_End( bi_out, &frm );
	}
}


/*
  ==================================================
  at standart interface

  ==================================================
*/

/*
  ==============================
  ComPlayer

  ==============================
*/
static const char * ComPlayer( ati_t *atif, const char *in )
{
// 	at_player_t	*player;
	
// 	player = ADDR_OF_BASE( at_player_t, atif, atif );

	return "ok";
}

/*
  ==============================
  UnpackEventPlayer

  ==============================
*/
static void UnpackEventPlayer( ati_t *atif, unique_t id, eventType type, byte_iter_t *bi )
{
	at_player_t	*player;
	
	player = ADDR_OF_BASE( at_player_t, atif, atif );
	
	if ( player->ev_valid )
	{
		__warning( "override unhandled event\n" );
	}

	if ( type != eventType_server_update_player )
	{
		__error( "unknown event\n" );
	}

	player->ev_speed = ByteIter_Unpackf( bi );
	player->ev_strafespeed = ByteIter_Unpackf( bi );
	player->ev_lon = ByteIter_Unpackf( bi );
	player->ev_lat = ByteIter_Unpackf( bi );
	player->ev_shoot = ByteIter_Unpacki( bi );
	player->ev_use = ByteIter_Unpacki( bi );
	player->ev_jump = ByteIter_Unpacki( bi );
	player->ev_weapon = ByteIter_Unpacki( bi );

	player->ev_valid = true;
	player->has_human_input = true;
}

/*
  ==============================
  RunPlayer

  ==============================
*/


static void InitPlayerFromClass( at_player_t *player, hobj_t *player_obj )
{
	hpair_t		*pair;

	pair = FindHPair( player_obj, "nickname" );
	if ( pair )
	{
		strncpy( player->nickname, pair->value, SV_PLAYER_NICKNAME_SIZE-1);
	}

	player->numfrag = 0;
}

static void PlayerEmitTypeInfoEvent( ati_t *atif )
{
	byte_iter_t	frm;
	
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
//	ByteIter_Packi( &frm, eventType_client_typeinfo_player );
	ByteIter_Packi( &frm, eventType_client_typeinfo_view );
	PackFrame_End( bi_out, &frm );
}

static void PlayerEmitUpdateEvent( ati_t *atif )
{
	byte_iter_t	frm;
	at_player_t	*player;

	player = ADDR_OF_BASE( at_player_t, atif, atif );

	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_ipo );
//	ByteIter_Packi( &frm, sv_time );
	ByteIter_Pack3fv( &frm, player->origin );
	ByteIter_Pack3fv( &frm, player->pos_move );
	PackFrame_End( bi_out, &frm );
}

static void PlayerEmitStyleEvent( ati_t *atif )
{
	byte_iter_t	frm;
// 	at_player_t	*player;

// 	player = ADDR_OF_BASE( at_player_t, atif, atif );

	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_style );
	ByteIter_Packi( &frm, viewStyle_player );
	PackFrame_End( bi_out, &frm );
}

static void PlayerEmitHudEvent( ati_t *atif )
{
	byte_iter_t	frm;
	at_player_t	*player;
	int		quad_sec;

	player = ADDR_OF_BASE( at_player_t, atif, atif );

	quad_sec = ( sv_time < player->quad_until )
		? (int)( ( player->quad_until - sv_time + 999 ) / 1000 )
		: 0;

	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_hud );
	ByteIter_Packi( &frm, player->health );
	ByteIter_Packi( &frm, player->numfrag );
	ByteIter_Packi( &frm, player->armor );
	ByteIter_Packi( &frm, quad_sec );
	ByteIter_Packi( &frm, player->keys );
	ByteIter_Packi( &frm, player->ammo_rockets );
	ByteIter_Packi( &frm, player->ammo_shells );
	ByteIter_Packi( &frm, player->last_pickup_style );
	ByteIter_Packi( &frm, player->pickup_seq );
	PackFrame_End( bi_out, &frm );
}

static void PlayerEmitNicknameEvent( ati_t *atif )
{
	byte_iter_t	frm;
	at_player_t	*player;
	
	player = ADDR_OF_BASE( at_player_t, atif, atif );
	
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_nickname );
	ByteIter_Packnbv( &frm, player->nickname, SV_PLAYER_NICKNAME_SIZE );
	PackFrame_End( bi_out, &frm );
}


static void PlayerEmitDestroyEvent( ati_t *atif )
{
	byte_iter_t	frm;
	
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_destroy );
	PackFrame_End( bi_out, &frm );	
}

static void PlayerEmitMoveEvent( ati_t *atif )
{
	byte_iter_t	frm;
	at_player_t	*player;

	player = ADDR_OF_BASE( at_player_t, atif, atif );
	
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_move );
	ByteIter_Packi( &frm, player->move );
	PackFrame_End( bi_out, &frm );
}

static void PlayerEmitAnglesEvent( ati_t *atif )
{
	byte_iter_t	frm;
	at_player_t	*player;

	player = ADDR_OF_BASE( at_player_t, atif, atif );

	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, atif->id );
	ByteIter_Packi( &frm, eventType_client_obj_update_angles );
	ByteIter_Packf( &frm, player->lon );
	ByteIter_Packf( &frm, player->lat );
	ByteIter_Packf( &frm, 0.0f );
	PackFrame_End( bi_out, &frm );
}

static fp_t BotProbeDirection( at_player_t *player, fp_t angle_deg, fp_t dist )
{
	fp_t		rad = angle_deg * ( M_PI / 180.0 );
	vec3d_t		to, clip_pos, clip_norm;
	fp_t		scale;

	to[0] = player->origin[0] + sin( rad ) * dist;
	to[1] = player->origin[1];
	to[2] = player->origin[2] + cos( rad ) * dist;

	scale = L_TraceClipBoundBoxMove( player->rel_min, player->rel_max, player->origin, to, clip_pos, clip_norm );

	// Avoid running straight off a steep drop-off if forward probe is open
	if ( scale > 0.35f )
	{
		vec3d_t		drop_to, drop_pos, drop_norm;
		fp_t		drop_scale;

		Vec3dCopy( drop_to, clip_pos );
		drop_to[1] -= 112.0f;
		drop_scale = L_TraceClipBoundBoxMove( player->rel_min, player->rel_max, clip_pos, drop_to, drop_pos, drop_norm );
		if ( drop_scale >= 0.99f )
		{
			scale *= 0.25f;
		}
	}

	return scale;
}

static fp_t BotNormalizeAngle( fp_t a )
{
	while ( a > 180.0f ) a -= 360.0f;
	while ( a < -180.0f ) a += 360.0f;
	return a;
}

static bool_t BotHasLOS( vec3d_t from, vec3d_t to )
{
	vec3d_t		delta, dir, cur;
	fp_t		dist, traveled = 0.0f;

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

static at_player_t * BotFindTarget( at_player_t *self, fp_t *out_dist )
{
	ati_t		*ati;
	at_player_t	*best = NULL;
	fp_t		best_dist = 1100.0f;

	for ( ati = sv_run.head.next; ati != &sv_run.tail; ati = ati->next )
	{
		if ( !ati->ati_obj || strcmp( ati->ati_obj->type, "player" ) )
			continue;

		at_player_t *other = ADDR_OF_BASE( at_player_t, atif, ati );
		if ( other == self || other->is_dead )
			continue;

		vec3d_t d;
		Vec3dSub( d, other->origin, self->origin );
		fp_t dist = Vec3dLen( d );
		if ( dist < best_dist && BotHasLOS( self->origin, other->origin ) )
		{
			best_dist = dist;
			best = other;
		}
	}

	if ( out_dist )
		*out_dist = best_dist;
	return best;
}

static void BotThink( at_player_t *player )
{
	sh_var_t	*var_bot = g_api.SH_GetVar( "sv_bot_ai" );
	if ( var_bot && var_bot->string[0] != '\0' && var_bot->ivalue == 0 )
	{
		return;
	}

	if ( player->is_dead )
	{
		return;
	}

	if ( !player->bot_init )
	{
		player->bot_init = true;
		player->bot_weapon = rand() % 3;
		player->bot_lon = (fp_t)( rand() % 360 ) - 180.0f;
		player->bot_target_lon = player->bot_lon;
		player->bot_next_decide = sv_time;
		player->bot_next_jump = sv_time + 1500 + ( rand() % 2500 );
		player->bot_stuck_check = sv_time + 400;
		player->bot_next_fire = sv_time + 1000 + ( rand() % 1000 );
		player->bot_next_strafe = sv_time + 600;
		player->bot_strafe_dir = ( rand() & 1 ) ? 1 : -1;
		Vec3dCopy( player->bot_last_pos, player->origin );
	}

	player->ev_weapon = player->bot_weapon;
	player->ev_shoot = 0;
	player->ev_use = 0;
	player->ev_jump = 0;
	player->ev_strafespeed = 0.0f;

	// Combat AI (active unless `let sv_bot_fire 0`)
	sh_var_t *var_fire = g_api.SH_GetVar( "sv_bot_fire" );
	bool_t fire_enabled = ( !var_fire || var_fire->string[0] == '\0' || var_fire->ivalue != 0 );

	if ( fire_enabled )
	{
		fp_t		target_dist = 0.0f;
		at_player_t	*target = BotFindTarget( player, &target_dist );

		if ( target )
		{
			vec3d_t d;
			Vec3dSub( d, target->origin, player->origin );
			// Aim slightly toward target chest
			d[1] -= 10.0f;
			fp_t horiz = sqrt( d[0]*d[0] + d[2]*d[2] );
			fp_t aim_lon = atan2( d[0], d[2] ) * ( 180.0f / M_PI );
			fp_t aim_lat = ( horiz > 1.0f ) ? ( -atan2( d[1], horiz ) * ( 180.0f / M_PI ) ) : 0.0f;

			// Turn smoothly toward opponent
			fp_t diff = BotNormalizeAngle( aim_lon - player->bot_lon );
			fp_t max_turn = 340.0f * sv_delta_sec;
			if ( diff > max_turn ) diff = max_turn;
			if ( diff < -max_turn ) diff = -max_turn;
			player->bot_lon = BotNormalizeAngle( player->bot_lon + diff );

			if ( sv_time >= player->bot_next_strafe )
			{
				player->bot_strafe_dir = ( rand() & 1 ) ? 1 : -1;
				player->bot_next_strafe = sv_time + 600 + ( rand() % 900 );
			}

			fp_t fwd_clear = BotProbeDirection( player, player->bot_lon, 84.0f );
			player->ev_lon = player->bot_lon;
			player->ev_lat = aim_lat;

			if ( player->bot_weapon == 2 )
			{
				// GUCCI Chainsaw: relentless sprint toward victim & shred in melee range!
				player->ev_speed = ( target_dist > 56.0f && fwd_clear > 0.25f ) ? 245.0f : 60.0f;
				player->ev_strafespeed = ( target_dist < 140.0f ) ? ( player->bot_strafe_dir * 70.0f ) : 0.0f;
				if ( target_dist < 120.0f && fabs( diff ) < 28.0f )
				{
					player->ev_shoot = 1;
				}
			}
			else if ( player->bot_weapon == 1 )
			{
				// Shotgun: close to mid-short range, strafe, and blast
				if ( target_dist > 340.0f && fwd_clear > 0.35f )
					player->ev_speed = 215.0f;
				else if ( target_dist < 120.0f )
					player->ev_speed = -120.0f;
				else
					player->ev_speed = 40.0f;
				player->ev_strafespeed = player->bot_strafe_dir * 150.0f;

				if ( target_dist < 560.0f && fabs( diff ) < 16.0f && sv_time >= player->bot_next_fire )
				{
					// Slight human-like aim jitter
					player->ev_lon = BotNormalizeAngle( player->bot_lon + ( ( rand() % 9 ) - 4 ) );
					player->ev_lat += ( ( rand() % 7 ) - 3 );
					player->ev_shoot = 1;
					player->bot_next_fire = sv_time + 1150 + ( rand() % 550 );
				}
			}
			else
			{
				// Rocket Launcher: keep safe standoff distance, strafe, lob dodgeable rockets
				if ( target_dist < 220.0f )
					player->ev_speed = -170.0f;
				else if ( target_dist > 500.0f && fwd_clear > 0.35f )
					player->ev_speed = 205.0f;
				else
					player->ev_speed = 0.0f;
				player->ev_strafespeed = player->bot_strafe_dir * 165.0f;

				if ( target_dist > 145.0f && target_dist < 950.0f && fabs( diff ) < 14.0f && sv_time >= player->bot_next_fire )
				{
					player->ev_lon = BotNormalizeAngle( player->bot_lon + ( ( rand() % 11 ) - 5 ) );
					player->ev_lat += ( ( rand() % 7 ) - 3 );
					player->ev_shoot = 1;
					player->bot_next_fire = sv_time + 1350 + ( rand() % 650 );
				}
			}

			if ( player->is_ground && sv_time >= player->bot_next_jump )
			{
				if ( ( rand() % 4 ) == 0 )
					player->ev_jump = 1;
				player->bot_next_jump = sv_time + 1800 + ( rand() % 2500 );
			}
			return;
		}
	}

	bool_t need_steer = false;
	fp_t fwd_clear = BotProbeDirection( player, player->bot_lon, 96.0f );
	if ( fwd_clear < 0.75f )
	{
		need_steer = true;
	}

	if ( sv_time >= player->bot_stuck_check )
	{
		fp_t dx = player->origin[0] - player->bot_last_pos[0];
		fp_t dz = player->origin[2] - player->bot_last_pos[2];
		if ( dx*dx + dz*dz < 64.0f )
		{
			need_steer = true;
		}
		Vec3dCopy( player->bot_last_pos, player->origin );
		player->bot_stuck_check = sv_time + 400;
	}

	if ( need_steer || sv_time >= player->bot_next_decide )
	{
		static const fp_t offsets[7] = { 0.0f, 35.0f, -35.0f, 75.0f, -75.0f, 135.0f, 180.0f };
		fp_t best_score = -1.0f;
		fp_t best_angle = player->bot_lon + 120.0f;
		int i;

		for ( i = 0; i < 7; i++ )
		{
			fp_t cand = BotNormalizeAngle( player->bot_lon + offsets[i] + ( ( rand() % 21 ) - 10 ) );
			fp_t clear = BotProbeDirection( player, cand, 112.0f );
			// Slight preference for continuing forward when equally clear
			fp_t score = clear - ( fabs( offsets[i] ) / 720.0f ) + ( ( rand() % 100 ) / 1000.0f );
			if ( score > best_score )
			{
				best_score = score;
				best_angle = cand;
			}
		}

		player->bot_target_lon = best_angle;
		player->bot_next_decide = sv_time + ( need_steer ? 300 : ( 1200 + ( rand() % 1800 ) ) );
	}

	// Smoothly turn toward target heading
	fp_t diff = BotNormalizeAngle( player->bot_target_lon - player->bot_lon );
	fp_t max_turn = 220.0f * sv_delta_sec;
	if ( diff > max_turn ) diff = max_turn;
	if ( diff < -max_turn ) diff = -max_turn;
	player->bot_lon = BotNormalizeAngle( player->bot_lon + diff );

	player->ev_lon = player->bot_lon;
	player->ev_lat = 0.0f;
	player->ev_speed = ( fwd_clear > 0.35f ) ? 210.0f : 90.0f;

	if ( player->is_ground && sv_time >= player->bot_next_jump )
	{
		if ( fwd_clear > 0.6f && ( rand() % 3 ) == 0 )
		{
			player->ev_jump = 1;
		}
		player->bot_next_jump = sv_time + 2000 + ( rand() % 3000 );
	}
}

static void PlayerCheckMove( at_player_t *player )
{
	player->move = (playerMove)0;

//	player->move |= playerMove_walk;

	if ( player->is_dead )
	{
		player->move = (playerMove)(player->move | playerMove_dead);

		if ( player->is_tribaldead )
		{
			player->move = (playerMove)(player->move | playerMove_tribaldead);
		}
		return;
	}

	if ( !player->is_walking )
	{
		// jump move
		player->move = (playerMove)(player->move | playerMove_jump);
	}
	else
	{
		player->move = (playerMove)(player->move | playerMove_walk);
	}

	if ( sv_time - player->time_last_shoot < 500 )
	{
		// shoot move
		player->move = (playerMove)(player->move |playerMove_attack);
	}

	if ( sv_time - player->time_last_hurt < 800 )
	{
		// pain move
		player->move = (playerMove)(player->move | playerMove_pain);
	}

	{
		int w = player->has_human_input ? player->ev_weapon : player->bot_weapon;
		if ( w == 1 )
			player->move = (playerMove)(player->move | playerMove_weapon_shotgun);
		else if ( w == 2 )
			player->move = (playerMove)(player->move | playerMove_weapon_chainsaw);
	}

	if ( sv_time < player->quad_until )
	{
		player->move = (playerMove)(player->move | playerMove_quad);
	}

	if ( player->hazard_type == hazardType_lava )
		player->move = (playerMove)(player->move | playerMove_lava);
	else if ( player->hazard_type == hazardType_slime )
		player->move = (playerMove)(player->move | playerMove_slime);
	else if ( player->hazard_type == hazardType_water )
		player->move = (playerMove)(player->move | playerMove_water);
}

static void PlayerEmitPickupGfx( vec3d_t origin, gfxStyle gfx )
{
	byte_iter_t frm;
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, UNIQUE_INVALIDE );
	ByteIter_Packi( &frm, eventType_client_gfx_create );
	ByteIter_Packi( &frm, gfx );
	ByteIter_Pack3fv( &frm, origin );
	PackFrame_End( bi_out, &frm );
}

static void PlayerCollide_func( ati_t *self, ati_t *other )
{
	at_player_t	*player;
       
	player = ADDR_OF_BASE( at_player_t, atif, self );

	if ( !strcmp( other->ati_obj->type, "switch" ) )
	{
		other->ftbl->Com( other, "inside" );
		if ( player->ev_use )
		{
			other->ftbl->Com( other, "use" );
		}
	}
	else if ( !strcmp( other->ati_obj->type, "door" ) && !player->is_dead )
	{
		char cmd[32];
		const char *res;

		sprintf( cmd, "%s %d", player->ev_use ? "use" : "touch", player->keys );
		res = other->ftbl->Com( other, cmd );
		if ( res && player->has_human_input )
		{
			if ( !strcmp( res, "unlocked" ) )
			{
				player->last_pickup_style = hudMsg_door_unlocked;
				player->pickup_seq++;
				player->time_door_msg = sv_time;
			}
			else if ( sv_time >= player->time_door_msg + 1800 )
			{
				int msg_id = 0;
				if ( !strcmp( res, "need_red" ) )
					msg_id = hudMsg_need_key_red;
				else if ( !strcmp( res, "need_blue" ) )
					msg_id = hudMsg_need_key_blue;
				else if ( !strcmp( res, "need_yellow" ) )
					msg_id = hudMsg_need_key_yellow;
				else if ( !strcmp( res, "need_switch" ) )
					msg_id = hudMsg_door_need_switch;

				if ( msg_id )
				{
					player->last_pickup_style = msg_id;
					player->pickup_seq++;
					player->time_door_msg = sv_time;
					PlayerEmitPickupGfx( player->origin, gfxStyle_door_locked );
				}
			}
		}
	}
	else if ( !strcmp( other->ati_obj->type, "item" ) && !player->is_dead )
	{
		const char *style = other->ftbl->Com( other, "query" );
		bool_t took = false;
		itemStyle picked = itemStyle_none;
		gfxStyle gfx = gfxStyle_none;

		if ( !style || !strcmp( style, "inactive" ) )
			return;

		if ( !strcmp( style, "health" ) )
		{
			if ( player->health < 100 )
			{
				player->health += 25;
				if ( player->health > 100 )
					player->health = 100;
				took = true;
				picked = itemStyle_health;
				gfx = gfxStyle_pickup_health;
			}
		}
		else if ( !strcmp( style, "megahealth" ) )
		{
			if ( player->health < 200 )
			{
				player->health += 100;
				if ( player->health > 200 )
					player->health = 200;
				player->time_overheal_decay = sv_time + 2000;
				took = true;
				picked = itemStyle_megahealth;
				gfx = gfxStyle_pickup_powerup;
			}
		}
		else if ( !strcmp( style, "armor" ) )
		{
			if ( player->armor < 200 )
			{
				player->armor += 100;
				if ( player->armor > 200 )
					player->armor = 200;
				took = true;
				picked = itemStyle_armor;
				gfx = gfxStyle_pickup_armor;
			}
		}
		else if ( !strcmp( style, "quad" ) )
		{
			msec_t base = ( sv_time < player->quad_until ) ? player->quad_until : sv_time;
			player->quad_until = base + 25000;
			if ( player->quad_until > sv_time + 45000 )
				player->quad_until = sv_time + 45000;
			took = true;
			picked = itemStyle_quad;
			gfx = gfxStyle_pickup_powerup;
		}
		else if ( !strcmp( style, "rocket" ) )
		{
			if ( player->ammo_rockets < 99 )
			{
				player->ammo_rockets += 8;
				if ( player->ammo_rockets > 99 )
					player->ammo_rockets = 99;
				took = true;
				picked = itemStyle_rocket;
				gfx = gfxStyle_pickup_weapon;
			}
		}
		else if ( !strcmp( style, "rlaunch" ) )
		{
			if ( player->ammo_rockets < 99 )
			{
				player->ammo_rockets += 10;
				if ( player->ammo_rockets > 99 )
					player->ammo_rockets = 99;
				took = true;
				picked = itemStyle_rlaunch;
				gfx = gfxStyle_pickup_weapon;
			}
		}
		else if ( !strcmp( style, "shells" ) )
		{
			if ( player->ammo_shells < 99 )
			{
				player->ammo_shells += 12;
				if ( player->ammo_shells > 99 )
					player->ammo_shells = 99;
				took = true;
				picked = itemStyle_shells;
				gfx = gfxStyle_pickup_weapon;
			}
		}
		else if ( !strcmp( style, "shotgun" ) )
		{
			if ( player->ammo_shells < 99 )
			{
				player->ammo_shells += 16;
				if ( player->ammo_shells > 99 )
					player->ammo_shells = 99;
				took = true;
				picked = itemStyle_shotgun;
				gfx = gfxStyle_pickup_weapon;
			}
		}
		else if ( !strcmp( style, "chainsaw" ) )
		{
			took = true;
			picked = itemStyle_chainsaw;
			gfx = gfxStyle_pickup_weapon;
		}
		else if ( !strcmp( style, "key_red" ) )
		{
			if ( !( player->keys & playerKey_red ) )
			{
				player->keys |= playerKey_red;
				took = true;
				picked = itemStyle_key_red;
				gfx = gfxStyle_pickup_key;
			}
		}
		else if ( !strcmp( style, "key_blue" ) )
		{
			if ( !( player->keys & playerKey_blue ) )
			{
				player->keys |= playerKey_blue;
				took = true;
				picked = itemStyle_key_blue;
				gfx = gfxStyle_pickup_key;
			}
		}
		else if ( !strcmp( style, "key_yellow" ) )
		{
			if ( !( player->keys & playerKey_yellow ) )
			{
				player->keys |= playerKey_yellow;
				took = true;
				picked = itemStyle_key_yellow;
				gfx = gfxStyle_pickup_key;
			}
		}

		if ( took )
		{
			other->ftbl->Com( other, "take" );
			player->last_pickup_style = picked;
			player->pickup_seq++;
			PlayerEmitPickupGfx( player->origin, gfx );
		}
	}
}


static ati_t *sg_hit_victim = NULL;

static bool_t ShotgunCheck_func( ati_t *self, ati_t *other )
{
	if ( other != self &&
	     ( !strcmp( other->ati_obj->type, "player" ) ||
	       !strcmp( other->ati_obj->type, "monster" ) ) )
	{
		sg_hit_victim = other;
		return true;
	}
	return false;
}

static void PlayerFireShotgun( ati_t *atif, at_player_t *player )
{
	const int	NUM_PELLETS = 10;
	const fp_t	MAX_RANGE = 1400.0f;
	vec3d_t		fwd, up_ref = { 0.0f, 1.0f, 0.0f }, right, up;
	ati_t		*victims[NUM_PELLETS];
	int		victim_hits[NUM_PELLETS];
	vec3d_t		victim_pos[NUM_PELLETS];
	int		num_victims = 0;
	int		wall_puffs = 0;
	int		i;

	// Emit booming shotgun sound gfx at shooter
	{
		byte_iter_t frm;
		PackFrame_Begin( bi_out, &frm );
		ByteIter_Packi( &frm, UNIQUE_INVALIDE );
		ByteIter_Packi( &frm, eventType_client_gfx_create );
		ByteIter_Packi( &frm, gfxStyle_shotgun_fire );
		ByteIter_Pack3fv( &frm, player->origin );
		PackFrame_End( bi_out, &frm );
	}

	Vec3dCopy( fwd, player->dir );
	Vec3dUnify( fwd );
	Vec3dCrossProduct( right, fwd, up_ref );
	if ( Vec3dLen( right ) < 0.01f )
	{
		Vec3dInit( right, 1.0f, 0.0f, 0.0f );
	}
	else
	{
		Vec3dUnify( right );
	}
	Vec3dCrossProduct( up, right, fwd );
	Vec3dUnify( up );

	for ( i = 0; i < NUM_PELLETS; i++ )
	{
		fp_t		spread_x = ( ( ( rand() % 2001 ) / 1000.0f ) - 1.0f ) * 0.085f;
		fp_t		spread_y = ( ( ( rand() % 2001 ) / 1000.0f ) - 1.0f ) * 0.055f;
		vec3d_t		pdir, seg_org, hit_pos;
		const fp_t	SEG_LEN = 256.0f;
		fp_t		traveled = 0.0f;

		Vec3dCopy( pdir, fwd );
		Vec3dMA( pdir, spread_x, right, pdir );
		Vec3dMA( pdir, spread_y, up, pdir );
		Vec3dUnify( pdir );

		Vec3dCopy( seg_org, player->origin );
		while ( traveled < MAX_RANGE )
		{
			fp_t step_len = ( MAX_RANGE - traveled < SEG_LEN ) ? ( MAX_RANGE - traveled ) : SEG_LEN;
			fp_t u_wall = L_TraceClipLineMove( seg_org, pdir, step_len );
			sg_hit_victim = NULL;
			fp_t u_obj = L_CollideMapClipLine( atif, seg_org, pdir, step_len, ShotgunCheck_func );

			if ( sg_hit_victim && u_obj >= 0.0f && u_obj < u_wall && u_obj < 0.99f )
			{
				Vec3dMA( hit_pos, u_obj * step_len, pdir, seg_org );

				int k;
				for ( k = 0; k < num_victims; k++ )
				{
					if ( victims[k] == sg_hit_victim )
						break;
				}
				if ( k == num_victims )
				{
					victims[num_victims] = sg_hit_victim;
					victim_hits[num_victims] = 1;
					Vec3dCopy( victim_pos[num_victims], hit_pos );
					num_victims++;
				}
				else
				{
					victim_hits[k]++;
				}

				if ( victim_hits[k] <= 3 )
				{
					byte_iter_t frm;
					PackFrame_Begin( bi_out, &frm );
					ByteIter_Packi( &frm, UNIQUE_INVALIDE );
					ByteIter_Packi( &frm, eventType_client_gfx_create );
					ByteIter_Packi( &frm, gfxStyle_shotgun_blood );
					ByteIter_Pack3fv( &frm, hit_pos );
					PackFrame_End( bi_out, &frm );
				}
				break;
			}
			else if ( u_wall < 0.99f )
			{
				if ( wall_puffs < 5 )
				{
					Vec3dMA( hit_pos, u_wall * step_len - 4.0f, pdir, seg_org );
					byte_iter_t frm;
					PackFrame_Begin( bi_out, &frm );
					ByteIter_Packi( &frm, UNIQUE_INVALIDE );
					ByteIter_Packi( &frm, eventType_client_gfx_create );
					ByteIter_Packi( &frm, gfxStyle_shotgun_hit );
					ByteIter_Pack3fv( &frm, hit_pos );
					PackFrame_End( bi_out, &frm );
					wall_puffs++;
				}
				break;
			}

			Vec3dMA( seg_org, step_len, pdir, seg_org );
			traveled += step_len;
		}
	}

	// Apply accumulated pellet damage & knockback per hit victim
	for ( i = 0; i < num_victims; i++ )
	{
		vec3d_t		kill_origin;
		vec3d_t		rel_min = { -64, -64, -64 };
		vec3d_t		rel_max = {  64,  64,  64 };
		fp_t		damage = 16.0f * (fp_t)victim_hits[i];

		// Place kill center slightly in front of victim toward shooter so knockback pushes away from gun
		Vec3dMA( kill_origin, -24.0f, fwd, victim_pos[i] );
		victims[i]->ftbl->Hurt( victims[i], atif, kill_origin, damage + 24.0f );

		// Notify client proxy killbox so blood/gib burst triggers on overkill
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, UNIQUE_INVALIDE );
			ByteIter_Packi( &frm, eventType_client_proxy_killbox );
			ByteIter_Pack3fv( &frm, kill_origin );
			ByteIter_Pack3fv( &frm, rel_min );
			ByteIter_Pack3fv( &frm, rel_max );
			PackFrame_End( bi_out, &frm );
		}
	}
}

static void PlayerFireChainsaw( ati_t *atif, at_player_t *player )
{
	const fp_t	RANGE = 115.0f;
	static const fp_t sweep_x[3] = { 0.0f, 0.14f, -0.14f };
	vec3d_t		fwd, up_ref = { 0.0f, 1.0f, 0.0f }, right;
	ati_t		*hit_target = NULL;
	vec3d_t		hit_pos;
	bool_t		hit_wall = false;
	vec3d_t		wall_pos;
	int		i;

	Vec3dCopy( fwd, player->dir );
	Vec3dUnify( fwd );
	Vec3dCrossProduct( right, up_ref, fwd );
	if ( Vec3dLen( right ) < 0.01f )
		Vec3dInit( right, 1.0f, 0.0f, 0.0f );
	else
		Vec3dUnify( right );

	for ( i = 0; i < 3; i++ )
	{
		vec3d_t rdir;
		Vec3dCopy( rdir, fwd );
		Vec3dMA( rdir, sweep_x[i], right, rdir );
		Vec3dUnify( rdir );

		fp_t u_wall = L_TraceClipLineMove( player->origin, rdir, RANGE );
		sg_hit_victim = NULL;
		fp_t u_obj = L_CollideMapClipLine( atif, player->origin, rdir, RANGE, ShotgunCheck_func );

		if ( sg_hit_victim && u_obj >= 0.0f && u_obj < u_wall && u_obj < 0.99f )
		{
			hit_target = sg_hit_victim;
			Vec3dMA( hit_pos, u_obj * RANGE, rdir, player->origin );
			break;
		}
		else if ( i == 0 && u_wall < 0.85f )
		{
			hit_wall = true;
			Vec3dMA( wall_pos, u_wall * RANGE - 4.0f, rdir, player->origin );
		}
	}

	if ( hit_target )
	{
		vec3d_t		kill_origin;
		vec3d_t		rel_min = { -64, -64, -64 };
		vec3d_t		rel_max = {  64,  64,  64 };

		Vec3dMA( kill_origin, -16.0f, fwd, hit_pos );
		// 36+ damage per rapid slice -> 3 slices (~0.33s) shreds & triggers 3D gibs!
		hit_target->ftbl->Hurt( hit_target, atif, kill_origin, 54.0f );

		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, UNIQUE_INVALIDE );
			ByteIter_Packi( &frm, eventType_client_gfx_create );
			ByteIter_Packi( &frm, gfxStyle_chainsaw_hit );
			ByteIter_Pack3fv( &frm, hit_pos );
			PackFrame_End( bi_out, &frm );
		}
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, UNIQUE_INVALIDE );
			ByteIter_Packi( &frm, eventType_client_proxy_killbox );
			ByteIter_Pack3fv( &frm, kill_origin );
			ByteIter_Pack3fv( &frm, rel_min );
			ByteIter_Pack3fv( &frm, rel_max );
			PackFrame_End( bi_out, &frm );
		}
	}
	else if ( hit_wall )
	{
		byte_iter_t frm;
		PackFrame_Begin( bi_out, &frm );
		ByteIter_Packi( &frm, UNIQUE_INVALIDE );
		ByteIter_Packi( &frm, eventType_client_gfx_create );
		ByteIter_Packi( &frm, gfxStyle_shotgun_hit );
		ByteIter_Pack3fv( &frm, wall_pos );
		PackFrame_End( bi_out, &frm );
	}
}

static void RunPlayer( ati_t *atif, atiRun run )
{
	at_player_t	*player;

//	__named_message( "\n" );

	player = ADDR_OF_BASE( at_player_t, atif, atif );

	if ( run == atiRun_think1 )
	{
		if ( atif->frame_count == 0 )
		{
			// first call, init at_player
			InitPlayerFromClass( player, atif->ati_obj );
			PlayerRespawn ( player );

			// make id public
			L_AtiRegisterId( atif );

			{
//				vec3d_t		rel_min = { -16, -64, -16 };
//				vec3d_t		rel_max = { 16, 16, 16 };	
	
				// smilie test


				L_MoveVolumeSetRelativeBoundBox( &player->move_vol, player->rel_min, player->rel_max );
			}		

		}

		if ( PlayerCheckRespawn( player ) )
		{
			PlayerRespawn ( player );
		}

		// Classic Quake overheal decay above 100 HP (1 HP/sec)
		if ( !player->is_dead && player->health > 100 && sv_time >= player->time_overheal_decay + 1000 )
		{
			player->health--;
			player->time_overheal_decay = sv_time;
		}
		
		if ( player->ev_valid == false )
		{
			player->ev_speed = 0.0;	
			player->ev_strafespeed = 0.0;
			player->ev_shoot = 0;
			player->ev_use = 0;
			player->ev_jump = 0;

			if ( !player->has_human_input )
			{
				BotThink( player );
			}
		}

		player->ev_valid = false;

		ModifyPlayer( player );
		
		{
			vec3d_t		mv_min;
			vec3d_t		mv_max;

			L_MoveVolumeSetFromPos( &player->move_vol, player->origin );
			L_MoveVolumeSetToPos( &player->move_vol, player->pos_move );

			L_MoveVolumeGetBoundBox( &player->move_vol, mv_min, mv_max );
			L_CollideMapAddAtiWithBoundBox( atif, mv_min, mv_max );
		}
	}

	else if ( run == atiRun_think2 )
	{	
		if ( player->ev_use )
		{
//			__named_message( "use\n" );
		}
		if ( player->ev_shoot )
		{
			sh_var_t *var_inf = g_api.SH_GetVar( "sv_infinite_ammo" );
			bool_t inf_ammo = ( !player->has_human_input ) || ( var_inf && var_inf->ivalue );

			if ( player->ev_weapon == 2 )
			{
				// GUCCI Chainsaw: rapid melee shredding every 110 msec (always infinite)
				if ( sv_time - player->time_last_shoot > 110 && !player->is_dead )
				{
					PlayerFireChainsaw( atif, player );
					if ( player->has_human_input )
						L_AlertMonstersAt( player->origin, 420.0f, atif );
					player->time_last_shoot = sv_time;
				}
			}
			else if ( player->ev_weapon == 1 )
			{
				// Shotgun: 10-pellet spread blast every 750 msec
				if ( sv_time - player->time_last_shoot > 750 && !player->is_dead && ( inf_ammo || player->ammo_shells > 0 ) )
				{
					if ( !inf_ammo )
						player->ammo_shells--;
					PlayerFireShotgun( atif, player );
					if ( player->has_human_input )
						L_AlertMonstersAt( player->origin, 750.0f, atif );
					player->time_last_shoot = sv_time;
				}
			}
			else
			{
				// Rocket launcher: shoots every 500 msec from right-hand launcher muzzle converging on crosshair
				if ( sv_time - player->time_last_shoot > 500 && !player->is_dead && ( inf_ammo || player->ammo_rockets > 0 ) )
				{
					if ( !inf_ammo )
						player->ammo_rockets--;
					if ( player->has_human_input )
						L_AlertMonstersAt( player->origin, 850.0f, atif );
					unique_t	id_rocket;
					hobj_t		*obj_rocket;
					vec3d_t		fwd, up_ref = { 0.0f, 1.0f, 0.0f }, right, up;
					vec3d_t		muzzle_ofs, muzzle_dir, muzzle_org, aim_pt, rocket_dir;
					fp_t		ofs_len, u_muzzle, u_aim;

					Vec3dCopy( fwd, player->dir );
					Vec3dUnify( fwd );
					Vec3dCrossProduct( right, up_ref, fwd );
					if ( Vec3dLen( right ) < 0.01f )
						Vec3dInit( right, 1.0f, 0.0f, 0.0f );
					else
						Vec3dUnify( right );
					Vec3dCrossProduct( up, fwd, right );
					Vec3dUnify( up );

					// Find crosshair aim target so muzzle-launched rocket still hits dead center
					u_aim = L_TraceClipLineMove( player->origin, fwd, 1024.0f );
					fp_t aim_dist = u_aim * 1024.0f;
					if ( aim_dist < 64.0f )
						aim_dist = 64.0f;
					Vec3dMA( aim_pt, aim_dist, fwd, player->origin );

					// Muzzle position matching first-person rlaunch1 barrel (+right, -up, +fwd)
					Vec3dScale( muzzle_ofs, 14.0f, fwd );
					Vec3dMA( muzzle_ofs, 9.5f, right, muzzle_ofs );
					Vec3dMA( muzzle_ofs, -7.5f, up, muzzle_ofs );

					ofs_len = Vec3dLen( muzzle_ofs );
					Vec3dCopy( muzzle_dir, muzzle_ofs );
					Vec3dUnify( muzzle_dir );
					u_muzzle = L_TraceClipLineMove( player->origin, muzzle_dir, ofs_len );
					Vec3dMA( muzzle_org, ( u_muzzle < 0.99f ? u_muzzle * 0.8f : 1.0f ) * ofs_len, muzzle_dir, player->origin );

					Vec3dSub( rocket_dir, aim_pt, muzzle_org );
					Vec3dUnify( rocket_dir );

					id_rocket = g_api.Map_GetUniqueID();
					obj_rocket = EasyNewClassFromID( "rocket", id_rocket );
					EasyNewVec3d( obj_rocket, "origin", muzzle_org );
					EasyNewVec3d( obj_rocket, "dir", rocket_dir );
					EasyNewClsref( obj_rocket, "owner", atif->ati_obj );
					
					L_SpawnTmpObject( obj_rocket, ATI_CreateRocket );

					player->time_last_shoot = sv_time;
				}
			}
		}
		if ( player->ev_jump )
		{
//			__named_message( "jump\n" );
		}

		L_CollideMapSelectAllAtiInBoundBox( atif, PlayerCollide_func );

		PlayerCheckMove( player );
			
		if ( (atif->frame_count&31) == 0 )
		{
			PlayerEmitTypeInfoEvent( atif );
			PlayerEmitStyleEvent( atif );
		}
		if ( (atif->frame_count&127) )
		{
			PlayerEmitNicknameEvent( atif );
		}


		PlayerEmitUpdateEvent( atif );
		PlayerEmitAnglesEvent( atif );
		PlayerEmitMoveEvent( atif );
		PlayerEmitHudEvent( atif );
		//
		// set player to new origin
		//
		Vec3dCopy( player->origin, player->pos_move );

		atif->frame_count++;
	}
}

/*
  ==============================
  HurtPlayer

  ==============================
*/
static void HurtPlayer( ati_t *self, ati_t *other, vec3d_t kill_center, fp_t destruction )
{
	at_player_t	*player;
	vec3d_t		shock_vec;

	fp_t		dist;
	int		hurt;

	player = ADDR_OF_BASE( at_player_t, atif, self );

	// already dead
	if ( player->is_dead )
	{
		return;
	}

	Vec3dSub( shock_vec, player->origin, kill_center );
	dist = Vec3dLen( shock_vec );
	Vec3dUnify( shock_vec );
	PlayerAccelerate( player, shock_vec, 700.0, 640.0 );

	//
	// calc hurt
	// 
	hurt = destruction - dist;
	if ( hurt < 0 )
		hurt = 0;
	
	hurt += 5;

	// Quad Damage multiplier from attacker
	if ( other && other->ati_obj && !strcmp( other->ati_obj->type, "player" ) )
	{
		at_player_t *attacker = ADDR_OF_BASE( at_player_t, atif, other );
		if ( sv_time < attacker->quad_until )
		{
			hurt *= ( self == other ) ? 2 : 4;
		}
	}

	// Armor absorbs 60% of incoming damage
	if ( player->armor > 0 && hurt > 0 )
	{
		int saved = ( hurt * 3 ) / 5;
		if ( saved > player->armor )
			saved = player->armor;
		player->armor -= saved;
		hurt -= saved;
	}

	player->health -= hurt;

	if ( player->health <= 0 )
	{
		vec3d_t		rel_min = { -24, -24, -24 };
		vec3d_t		rel_max = { 24, 24, 24 };	

		Vec3dCopy( player->rel_min, rel_min );
		Vec3dCopy( player->rel_max, rel_max );

		player->health = 0;
		player->is_dead = true;
		player->time_last_dead = sv_time;

		if ( hurt > 30 )
		{
			player->is_tribaldead = true;
		}
		else
		{
			player->is_tribaldead = false;
		}
	}

	// handle frags
	if ( player->is_dead )
	{		
		if ( self == other )
		{
			// suicide ...
			printf( " ************************** SUICIDE ! *********\n" );
			player->numfrag--;
		}
		else if ( other && other->ftbl->Seti )
		{
			other->ftbl->Seti( other, atiP_fragadd, 1 );
		}
	}

	// let the player fly
	player->time_last_hurt = sv_time;
}

/*
  ==============================
  GetiPlayer
  
  ==============================
*/
static int GetiPlayer( ati_t *self, atiP param )
{
	at_player_t	*player;
	player = ADDR_OF_BASE( at_player_t, atif, self );
	
	switch( param )
	{
	case atiP_is_ground:
		return player->is_ground;
	case atiP_keys:
		return player->keys;
	case atiP_quad_active:
		return ( sv_time < player->quad_until ) ? 1 : 0;
	default:
		__error( "param = %d\n", param );
	}

	return 0;
}

/*
  ==============================
  SetiPlayer
  
  ==============================
*/
static void SetiPlayer( ati_t *self, atiP param, int i )
{
	at_player_t	*player;
	player = ADDR_OF_BASE( at_player_t, atif, self );
	
	switch( param )
	{
	case atiP_fragadd:
		player->numfrag += i;
		break;
	default:
		__error( "param = %d\n", param );
	}
}


/*
  ==============================
  Get3fvPlayer

  ==============================
*/
static void Get3fvPlayer( ati_t *self, atiP param, fp_t fv[3] )
{
	at_player_t	*player;
	player = ADDR_OF_BASE( at_player_t, atif, self );
	
	switch( param )
	{
	case atiP_origin3fv:
		Vec3dCopy( fv, player->origin );
		break;
	case atiP_velocity3fv:
		Vec3dCopy( fv, player->velocity );
		break;
	default:
		__error( "param = %d\n", param );
	}
}

/*
  ==============================
  Set3fvPlayer

  ==============================
*/
static void Set3fvPlayer( ati_t *self, atiP param, fp_t fv[3] )
{
	at_player_t	*player;
	player = ADDR_OF_BASE( at_player_t, atif, self );
	
	switch( param )
	{
	case atiP_origin3fv:
		Vec3dCopy( player->origin, fv );
		Vec3dCopy( player->pos_move, fv );
		break;
	case atiP_velocity3fv:
		Vec3dCopy( player->velocity, fv );
		break;
	default:
		__error( "param = %d\n", param );
	}
}

/*
  ==============================
  DestroyPlayer

  ==============================
*/
static void DestroyPlayer( ati_t *atif )
{
	at_player_t	*player;

	PlayerEmitDestroyEvent( atif );

	L_AtiUnregisterId( atif );	
	DeepDestroyClass( atif->ati_obj );

	player = ADDR_OF_BASE( at_player_t, atif, atif );
	FREE( player );
}

/*
  ==================================================
  ATI_CreatePlayer

  ==================================================
*/
static bool_t		ftbl_valid = false;
static ati_ftbl_t	ftbl;

ati_t * ATI_CreatePlayer( hobj_t *player_obj )
{
	at_player_t		*player;

	if ( strcmp( player_obj->type, "player" ) )
		__error( "player_obj is not of type 'player'\n" );


	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, ati_ftbl_t );
		
		ftbl.Destroy = DestroyPlayer;
		ftbl.Com = ComPlayer;
		ftbl.UnpackEvent = UnpackEventPlayer;
		ftbl.Run = RunPlayer;

		ftbl.Hurt = HurtPlayer;

		ftbl.Geti = GetiPlayer;
		ftbl.Seti = SetiPlayer;
		ftbl.Get3fv = Get3fvPlayer;
		ftbl.Set3fv = Set3fvPlayer;
	}
	
	player = NEWTYPE( at_player_t );
	
	player->atif.ftbl = &ftbl;
	player->atif.id = StringToUnique( player_obj->name );
	player->atif.ati_obj = player_obj;
	player->atif.frame_count = 0;

	return &player->atif;
}
