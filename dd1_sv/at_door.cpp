/*
 * 3dyne Legacy Engine GPL Source Code
 *
 * Solid sliding doors with proximity/use/switch triggers, keycard locks,
 * dynamic solid AABB collision, and anti-crush reversal.
 */

// at_door.cpp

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
	doorState_closed = 0,
	doorState_opening,
	doorState_open,
	doorState_closing
} doorState;

typedef enum
{
	doorTrigger_auto = 0,
	doorTrigger_use,
	doorTrigger_switch
} doorTrigger;

typedef struct at_door_s
{
	ati_t		atif;

	// map configuration
	vec3d_t		closed_origin;
	vec3d_t		size;		// full extents (width, height, depth)
	vec3d_t		move_dir;	// unit slide direction
	fp_t		move_dist;	// slide travel in world units
	fp_t		speed;		// units per second
	fp_t		wait_sec;	// auto-close wait (<= 0: stay open)
	doorTrigger	trigger;
	doorStyle	style;
	int		locked_key;	// playerKey bitmask; cleared once unlocked

	// runtime motion state
	doorState	state;
	fp_t		frac;		// 0.0 = closed, 1.0 = fully open
	msec_t		time_close;
	vec3d_t		prev_origin;
	vec3d_t		cur_origin;

	// doorway trigger box (centered on closed_origin)
	vec3d_t		trig_min;
	vec3d_t		trig_max;

	bool_t		state_dirty;
	bool_t		was_moving;
} at_door_t;

static void DoorEmitGfx( vec3d_t origin, gfxStyle gfx )
{
	byte_iter_t frm;
	PackFrame_Begin( bi_out, &frm );
	ByteIter_Packi( &frm, UNIQUE_INVALIDE );
	ByteIter_Packi( &frm, eventType_client_gfx_create );
	ByteIter_Packi( &frm, gfx );
	ByteIter_Pack3fv( &frm, origin );
	PackFrame_End( bi_out, &frm );
}

static void DoorComputeOrigin( at_door_t *door, fp_t frac, vec3d_t out )
{
	Vec3dMA( out, door->move_dist * frac, door->move_dir, door->closed_origin );
}

static void DoorUpdateSolid( at_door_t *door )
{
	vec3d_t abs_min, abs_max;
	int k;

	for ( k = 0; k < 3; k++ )
	{
		fp_t half = door->size[k] * 0.5f;
		abs_min[k] = door->cur_origin[k] - half;
		abs_max[k] = door->cur_origin[k] + half;
	}
	L_SolidMapSet( &door->atif, abs_min, abs_max );
}

static bool_t DoorIsBlockedByEntity( at_door_t *door, vec3d_t test_origin )
{
	vec3d_t dmin, dmax;
	ati_t *ati;
	int k;

	for ( k = 0; k < 3; k++ )
	{
		fp_t half = door->size[k] * 0.5f + 4.0f;
		dmin[k] = test_origin[k] - half;
		dmax[k] = test_origin[k] + half;
	}

	for ( ati = sv_run.head.next; ati != &sv_run.tail; ati = ati->next )
	{
		if ( !ati->ati_obj || strcmp( ati->ati_obj->type, "player" ) )
			continue;
		if ( !ati->ftbl->Get3fv )
			continue;

		vec3d_t porg, pmin, pmax;
		ati->ftbl->Get3fv( ati, atiP_origin3fv, porg );
		// Player AABB: [-24, -64, -24] .. [+24, +16, +24]
		pmin[0] = porg[0] - 24.0f; pmax[0] = porg[0] + 24.0f;
		pmin[1] = porg[1] - 64.0f; pmax[1] = porg[1] + 16.0f;
		pmin[2] = porg[2] - 24.0f; pmax[2] = porg[2] + 24.0f;

		if ( Vec3dBBDoIntersect( dmin, dmax, pmin, pmax ) )
			return true;
	}
	return false;
}

static void DoorStartOpen( at_door_t *door )
{
	if ( door->state == doorState_closed || door->state == doorState_closing )
	{
		door->state = doorState_opening;
		DoorEmitGfx( door->cur_origin, gfxStyle_door_move );
	}
	else if ( door->state == doorState_open && door->wait_sec > 0.0f )
	{
		door->time_close = sv_time + (msec_t)( door->wait_sec * 1000.0f );
	}
}

static void DoorStartClose( at_door_t *door )
{
	if ( door->state == doorState_open || door->state == doorState_opening )
	{
		door->state = doorState_closing;
		DoorEmitGfx( door->cur_origin, gfxStyle_door_move );
	}
}

/*
  ==============================
  ComDoor

  ==============================
*/
static const char * ComDoor( ati_t *atif, const char *in )
{
	at_door_t *door = ADDR_OF_BASE( at_door_t, atif, atif );

	// Linked switch messages (L_SwitchableMap)
	if ( !strcmp( in, "is_on" ) )
	{
		if ( door->locked_key != 0 && door->trigger == doorTrigger_switch )
		{
			door->locked_key = 0;
			door->state_dirty = true;
		}
		DoorStartOpen( door );
		return "opened";
	}
	else if ( !strcmp( in, "is_off" ) )
	{
		if ( door->trigger == doorTrigger_switch )
		{
			DoorStartClose( door );
		}
		return "ok";
	}

	// Player proximity / use trigger: "touch <keys>" or "use <keys>"
	bool_t is_use = false;
	bool_t is_touch = false;
	int keys = 0;

	if ( !strncmp( in, "use", 3 ) )
	{
		is_use = true;
		if ( in[3] == ' ' )
			keys = atoi( in + 4 );
	}
	else if ( !strncmp( in, "touch", 5 ) )
	{
		is_touch = true;
		if ( in[5] == ' ' )
			keys = atoi( in + 6 );
	}
	else
	{
		return "ok";
	}

	if ( door->trigger == doorTrigger_switch )
	{
		if ( is_use && door->state == doorState_closed )
			return "need_switch";
		return "ok";
	}

	if ( door->trigger == doorTrigger_use && is_touch )
	{
		return "ok";
	}

	if ( door->locked_key != 0 )
	{
		if ( keys & door->locked_key )
		{
			door->locked_key = 0;
			door->state_dirty = true;
			DoorEmitGfx( door->cur_origin, gfxStyle_door_unlock );
			DoorStartOpen( door );
			return "unlocked";
		}
		if ( door->locked_key & playerKey_red )
			return "need_red";
		if ( door->locked_key & playerKey_blue )
			return "need_blue";
		return "need_yellow";
	}

	if ( door->state == doorState_closed || door->state == doorState_closing )
	{
		DoorStartOpen( door );
		return "opened";
	}
	else if ( door->state == doorState_open && door->wait_sec > 0.0f )
	{
		// Keep open while someone is in doorway
		door->time_close = sv_time + (msec_t)( door->wait_sec * 1000.0f );
	}

	return "ok";
}

/*
  ==============================
  InitDoorFromClass

  ==============================
*/
static void InitDoorFromClass( at_door_t *door, hobj_t *obj )
{
	hpair_t *pair;
	fp_t len;

	EasyFindVec3d( door->closed_origin, obj, "origin" );

	pair = FindHPair( obj, "size" );
	if ( pair )
		HPairCastToVec3d_safe( door->size, pair );
	else
		Vec3dInit( door->size, 128.0f, 128.0f, 24.0f );

	pair = FindHPair( obj, "move_dir" );
	if ( pair )
		HPairCastToVec3d_safe( door->move_dir, pair );
	else
		Vec3dInit( door->move_dir, 0.0f, 1.0f, 0.0f );

	len = Vec3dLen( door->move_dir );
	if ( len > 0.001f )
		Vec3dScale( door->move_dir, 1.0f / len, door->move_dir );
	else
		Vec3dInit( door->move_dir, 0.0f, 1.0f, 0.0f );

	pair = FindHPair( obj, "move_dist" );
	if ( pair )
	{
		HPairCastToFloat_safe( &door->move_dist, pair );
	}
	else
	{
		// Default travel: full extent along slide axis minus 8-unit frame lip
		fp_t axis_extent = fabs( door->move_dir[0] ) * door->size[0]
		                 + fabs( door->move_dir[1] ) * door->size[1]
		                 + fabs( door->move_dir[2] ) * door->size[2];
		door->move_dist = axis_extent - 8.0f;
		if ( door->move_dist < 16.0f )
			door->move_dist = 16.0f;
	}

	door->speed = 180.0f;
	pair = FindHPair( obj, "speed" );
	if ( pair )
		HPairCastToFloat_safe( &door->speed, pair );
	if ( door->speed < 16.0f )
		door->speed = 16.0f;

	door->wait_sec = 3.5f;
	pair = FindHPair( obj, "wait" );
	if ( pair )
		HPairCastToFloat_safe( &door->wait_sec, pair );

	door->trigger = doorTrigger_auto;
	pair = FindHPair( obj, "trigger" );
	if ( pair )
	{
		if ( !strcmp( pair->value, "use" ) )
			door->trigger = doorTrigger_use;
		else if ( !strcmp( pair->value, "switch" ) )
			door->trigger = doorTrigger_switch;
		else
			door->trigger = doorTrigger_auto;
	}

	door->locked_key = playerKey_none;
	pair = FindHPair( obj, "key" );
	if ( pair )
	{
		if ( !strcmp( pair->value, "red" ) )
			door->locked_key = playerKey_red;
		else if ( !strcmp( pair->value, "blue" ) )
			door->locked_key = playerKey_blue;
		else if ( !strcmp( pair->value, "yellow" ) )
			door->locked_key = playerKey_yellow;
	}

	// Default visual style matches key lock color, or metal
	if ( door->locked_key == playerKey_red )
		door->style = doorStyle_red;
	else if ( door->locked_key == playerKey_blue )
		door->style = doorStyle_blue;
	else if ( door->locked_key == playerKey_yellow )
		door->style = doorStyle_yellow;
	else
		door->style = doorStyle_metal;

	pair = FindHPair( obj, "style" );
	if ( pair )
	{
		if ( !strcmp( pair->value, "red" ) )
			door->style = doorStyle_red;
		else if ( !strcmp( pair->value, "blue" ) )
			door->style = doorStyle_blue;
		else if ( !strcmp( pair->value, "yellow" ) )
			door->style = doorStyle_yellow;
		else if ( !strcmp( pair->value, "metal" ) )
			door->style = doorStyle_metal;
	}

	// Optional linked switch (clsref)
	pair = FindHPair( obj, "switch" );
	if ( pair )
	{
		unique_t id_sw = StringToUnique( pair->value );
		if ( id_sw != UNIQUE_INVALIDE )
		{
			L_SwitchableMapAddAtiWithSwitchId( &door->atif, id_sw );
		}
	}

	door->state = doorState_closed;
	door->frac = 0.0f;
	door->time_close = 0;
	Vec3dCopy( door->prev_origin, door->closed_origin );
	Vec3dCopy( door->cur_origin, door->closed_origin );
	door->state_dirty = true;
	door->was_moving = true;

	// Trigger box: doorway extents expanded 56 units horizontally so players can approach comfortably
	door->trig_min[0] = -door->size[0] * 0.5f - 56.0f;
	door->trig_max[0] =  door->size[0] * 0.5f + 56.0f;
	door->trig_min[1] = -door->size[1] * 0.5f - 16.0f;
	door->trig_max[1] =  door->size[1] * 0.5f + 16.0f;
	door->trig_min[2] = -door->size[2] * 0.5f - 56.0f;
	door->trig_max[2] =  door->size[2] * 0.5f + 56.0f;
}

/*
  ==============================
  RunDoor

  ==============================
*/
static void RunDoor( ati_t *atif, atiRun run )
{
	at_door_t *door = ADDR_OF_BASE( at_door_t, atif, atif );

	if ( run == atiRun_think1 )
	{
		if ( atif->frame_count == 0 )
		{
			InitDoorFromClass( door, atif->ati_obj );
			L_AtiRegisterId( atif );
			DoorUpdateSolid( door );
		}

		Vec3dCopy( door->prev_origin, door->cur_origin );

		fp_t df = ( door->move_dist > 0.001f ) ? ( door->speed * sv_delta_sec / door->move_dist ) : 1.0f;

		if ( door->state == doorState_opening )
		{
			door->frac += df;
			if ( door->frac >= 1.0f )
			{
				door->frac = 1.0f;
				door->state = doorState_open;
				if ( door->wait_sec > 0.0f )
				{
					door->time_close = sv_time + (msec_t)( door->wait_sec * 1000.0f );
				}
			}
		}
		else if ( door->state == doorState_open )
		{
			if ( door->trigger != doorTrigger_switch &&
			     door->wait_sec > 0.0f &&
			     sv_time >= door->time_close )
			{
				if ( !DoorIsBlockedByEntity( door, door->closed_origin ) )
				{
					DoorStartClose( door );
				}
				else
				{
					door->time_close = sv_time + 500;
				}
			}
		}
		else if ( door->state == doorState_closing )
		{
			fp_t next_frac = door->frac - df;
			if ( next_frac < 0.0f )
				next_frac = 0.0f;

			vec3d_t next_origin;
			DoorComputeOrigin( door, next_frac, next_origin );

			// Anti-crush safety: reverse immediately if a player stands in the doorway
			if ( DoorIsBlockedByEntity( door, next_origin ) )
			{
				door->state = doorState_opening;
				DoorEmitGfx( door->cur_origin, gfxStyle_door_move );
			}
			else
			{
				door->frac = next_frac;
				if ( door->frac <= 0.0f )
				{
					door->frac = 0.0f;
					door->state = doorState_closed;
				}
			}
		}

		DoorComputeOrigin( door, door->frac, door->cur_origin );
		DoorUpdateSolid( door );

		// Register doorway trigger zone in collide map so players trigger proximity/use checks
		L_CollideMapAddAtiWithRelBoundBox( atif, door->closed_origin, door->trig_min, door->trig_max );
	}
	else if ( run == atiRun_think2 )
	{
		bool_t full_sync = ( atif->frame_count == 0 ) || ( ( ( atif->frame_count + atif->id ) & 31 ) == 0 );
		bool_t is_moving = ( door->state == doorState_opening || door->state == doorState_closing );

		if ( full_sync )
		{
			byte_iter_t frm;

			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_typeinfo_door );
			PackFrame_End( bi_out, &frm );

			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_style );
			ByteIter_Packi( &frm, door->style );
			PackFrame_End( bi_out, &frm );

			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_size );
			ByteIter_Pack3fv( &frm, door->size );
			PackFrame_End( bi_out, &frm );

			door->state_dirty = true;
		}

		if ( door->state_dirty )
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_state );
			ByteIter_Packi( &frm, door->locked_key );
			PackFrame_End( bi_out, &frm );
			door->state_dirty = false;
		}

		// Send smooth IPO whenever sliding, on settle frame, or on periodic sync
		if ( full_sync || is_moving || door->was_moving )
		{
			byte_iter_t frm;
			PackFrame_Begin( bi_out, &frm );
			ByteIter_Packi( &frm, atif->id );
			ByteIter_Packi( &frm, eventType_client_obj_update_ipo );
			ByteIter_Pack3fv( &frm, door->prev_origin );
			ByteIter_Pack3fv( &frm, door->cur_origin );
			PackFrame_End( bi_out, &frm );
		}

		door->was_moving = is_moving;
		atif->frame_count++;
	}
}

/*
  ==============================
  DestroyDoor

  ==============================
*/
static void DestroyDoor( ati_t *atif )
{
	at_door_t *door = ADDR_OF_BASE( at_door_t, atif, atif );

	L_SolidMapRemove( atif );
	DeepDestroyClass( atif->ati_obj );
	FREE( door );
}

/*
  ==================================================
  ATI_CreateDoor

  ==================================================
*/
static bool_t		ftbl_valid = false;
static ati_ftbl_t	ftbl;

ati_t * ATI_CreateDoor( hobj_t *door_obj )
{
	at_door_t *door;

	if ( strcmp( door_obj->type, "door" ) )
		__error( "door_obj is not of type 'door'\n" );

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, ati_ftbl_t );

		ftbl.Destroy = DestroyDoor;
		ftbl.Com = ComDoor;
		ftbl.UnpackEvent = NULL;
		ftbl.Run = RunDoor;
	}

	door = NEWTYPE( at_door_t );
	door->atif.ftbl = &ftbl;
	door->atif.id = StringToUnique( door_obj->name );
	door->atif.ati_obj = door_obj;
	door->atif.frame_count = 0;

	return &door->atif;
}
