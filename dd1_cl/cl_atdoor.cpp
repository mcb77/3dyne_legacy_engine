/*
 * 3dyne Legacy Engine GPL Source Code
 *
 * Client-side solid sliding door renderer with smooth IPO interpolation,
 * exact world-size scaling, keycard-colored skins, and lock indicator halos.
 */

// cl_atdoor.cpp

#include <math.h>
#include <stdio.h>

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"
#include "events.h"

typedef struct cl_at_door_s
{
	cl_ati_t	atif;

	doorStyle	style;
	int		locked_key;
	vec3d_t		size;
	bool_t		has_size;
	bool_t		rotate_90;

	// smooth IPO
	bool_t		has_ipo;
	vec3d_t		ipo1;
	vec3d_t		ipo2;
	vec3d_t		origin;

	ri_model_t	ri_model;
	ri_halo_t	ri_halo_front;
	ri_halo_t	ri_halo_back;
} cl_at_door_t;

static void DoorApplySkinAndScale( cl_at_door_t *door )
{
	const char	*tex_name = "gltex.door1.metal";
	g_resource_t	*tex_res;
	u_list_iter_t	iter;
	md_submodel_t	*sm;

	if ( !door->ri_model.md )
		return;

	switch ( door->style )
	{
	case doorStyle_red:    tex_name = "gltex.door1.red"; break;
	case doorStyle_blue:   tex_name = "gltex.door1.blue"; break;
	case doorStyle_yellow: tex_name = "gltex.door1.yellow"; break;
	default:               tex_name = "gltex.door1.metal"; break;
	}

	tex_res = g_api.GI_ResourceSearch( tex_name );

	if ( door->has_size )
	{
		door->rotate_90 = ( door->size[2] > door->size[0] ) ? true : false;
	}

	U_ListIterInit( &iter, &door->ri_model.md->submodel_list );
	for ( ; ( sm = (md_submodel_t *)U_ListIterNext( &iter ) ) ; )
	{
		if ( tex_res )
			sm->res_gltex = tex_res;

		if ( door->has_size )
		{
			// Inset rendered panel slightly relative to collision AABB so doors
			// placed flush with wall openings/pockets never z-fight adjacent faces.
			fp_t vis_w = ( door->rotate_90 ? door->size[2] : door->size[0] ) - 1.5f;
			fp_t vis_h = door->size[1] - 1.5f;
			fp_t vis_t = ( door->rotate_90 ? door->size[0] : door->size[2] ) - 3.0f;
			if ( vis_w < 4.0f ) vis_w = 4.0f;
			if ( vis_h < 4.0f ) vis_h = 4.0f;
			if ( vis_t < 4.0f ) vis_t = 4.0f;
			Vec3dInit( sm->scale, vis_w, vis_h, vis_t );
		}
	}
}

static void DoorEnsureModel( cl_at_door_t *door )
{
	if ( door->ri_model.md )
		return;

	if ( !g_api.GI_ResourceSearch( "moves.door1" ) )
	{
		__warning( "door1 model resource not loaded\n" );
		return;
	}

	door->ri_model.md = CL_CreateModelFromResourceName( "door1" );
	CL_ModelSetMoveByName( door->ri_model.md, "base_frame" );
	DoorApplySkinAndScale( door );
}

/*
  ==============================
  UnpackEventDoor

  ==============================
*/
static void UnpackEventDoor( cl_ati_t *atif, unique_t id, eventType type, byte_iter_t *bi )
{
	cl_at_door_t *door = ADDR_OF_BASE( cl_at_door_t, atif, atif );

	if ( type == eventType_client_obj_update_ipo )
	{
		ByteIter_Unpack3fv( bi, door->ipo1 );
		ByteIter_Unpack3fv( bi, door->ipo2 );
		door->has_ipo = true;
	}
	else if ( type == eventType_client_obj_update_pos )
	{
		ByteIter_Unpack3fv( bi, door->ipo1 );
		Vec3dCopy( door->ipo2, door->ipo1 );
		door->has_ipo = true;
	}
	else if ( type == eventType_client_obj_update_size )
	{
		ByteIter_Unpack3fv( bi, door->size );
		door->has_size = true;
		DoorEnsureModel( door );
		DoorApplySkinAndScale( door );
	}
	else if ( type == eventType_client_obj_update_style )
	{
		doorStyle st = (doorStyle)ByteIter_Unpacki( bi );
		if ( st != door->style )
		{
			door->style = st;
			DoorEnsureModel( door );
			DoorApplySkinAndScale( door );
		}
	}
	else if ( type == eventType_client_obj_update_state )
	{
		door->locked_key = ByteIter_Unpacki( bi );
	}
	else
	{
		__warning( "unknown event %d for client door '#%u'\n", type, id );
	}
}

/*
  ==============================
  RunDoor

  ==============================
*/
static void RunDoor( cl_ati_t *atif )
{
	cl_at_door_t *door = ADDR_OF_BASE( cl_at_door_t, atif, atif );

	if ( !door->has_ipo || !door->has_size )
		return;

	DoorEnsureModel( door );
	if ( !door->ri_model.md )
		return;

	// Smooth client-side interpolation between server ticks
	{
		fp_t scale = 1.0f;
		vec3d_t delta;
		if ( cl_sv_time_delta > 0.0001f )
		{
			scale = cl_sv_time / cl_sv_time_delta;
			if ( scale < 0.0f ) scale = 0.0f;
			if ( scale > 1.0f ) scale = 1.0f;
		}
		Vec3dSub( delta, door->ipo2, door->ipo1 );
		Vec3dMA( door->origin, scale, delta, door->ipo1 );
	}

	Vec3dCopy( door->ri_model.ref_origin, door->origin );
	Matrix3SetupRotate( door->ri_model.ref_axis, 0.0f, 0.0f, door->rotate_90 ? (fp_t)( M_PI * 0.5 ) : 0.0f );
	g_api.Render_Model( &door->ri_model );

	// Glowing colored lock indicator halos on both faces while locked
	if ( door->locked_key != 0 )
	{
		g_resource_t *halo_tex = g_api.GI_ResourceSearch( "gltex.fx.halo1" );
		if ( halo_tex )
		{
			unsigned char r = 255, g = 220, b = 55;
			if ( door->locked_key & playerKey_red )
			{
				r = 255; g = 55; b = 55;
			}
			else if ( door->locked_key & playerKey_blue )
			{
				r = 60; g = 145; b = 255;
			}

			fp_t half_t = ( door->rotate_90 ? door->size[0] : door->size[2] ) * 0.5f + 4.0f;
			vec3d_t p1, p2;
			Vec3dCopy( p1, door->origin );
			Vec3dCopy( p2, door->origin );
			if ( door->rotate_90 )
			{
				p1[0] += half_t;
				p2[0] -= half_t;
			}
			else
			{
				p1[2] += half_t;
				p2[2] -= half_t;
			}

			ri_halo_t *hs[2] = { &door->ri_halo_front, &door->ri_halo_back };
			vec3d_t *ps[2] = { &p1, &p2 };
			int hi;
			for ( hi = 0; hi < 2; hi++ )
			{
				Vec3dCopy( hs[hi]->origin, *ps[hi] );
				hs[hi]->rgba[0] = r;
				hs[hi]->rgba[1] = g;
				hs[hi]->rgba[2] = b;
				hs[hi]->rgba[3] = 220;
				hs[hi]->width = 0.22f;
				hs[hi]->height = 0.22f * 1.33f;
				hs[hi]->rotate = 0.0f;
				hs[hi]->gltex_res = halo_tex;
				g_api.Render_Halo( hs[hi] );
			}
		}
	}
}

/*
  ==============================
  DestroyDoor

  ==============================
*/
static void DestroyDoor( cl_ati_t *atif )
{
	cl_at_door_t *door = ADDR_OF_BASE( cl_at_door_t, atif, atif );
	FREE( door );
}

/*
  ==================================================
  CL_CreateDoor

  ==================================================
*/
static bool_t		ftbl_valid = false;
static cl_ati_ftbl_t	ftbl;

cl_ati_t * CL_CreateDoor( unique_t id, byte_iter_t *bi )
{
	cl_at_door_t *door;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyDoor;
		ftbl.UnpackEvent = UnpackEventDoor;
		ftbl.Run = RunDoor;
	}

	door = NEWTYPE( cl_at_door_t );
	door->atif.ftbl = &ftbl;
	door->atif.id = id;
	door->style = doorStyle_metal;
	door->locked_key = 0;

	return &door->atif;
}
