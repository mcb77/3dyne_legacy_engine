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



// cl_atitem.c

#include <math.h>

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"

#include "events.h"

typedef struct cl_at_item_s
{
	cl_ati_t		atif;

	itemStyle		style;
	bool_t			active;
	vec3d_t			origin;

	// render info
	ri_sprite_t		ri_sprite;
	ri_model_t		ri_model;
	ri_halo_t		ri_halo;
	ri_local_light_t	ri_llight;
} cl_at_item_t;

static void ItemOverrideSubmodelTexture( md_t *md, const char *gltex_name )
{
	g_resource_t	*res;
	u_list_iter_t	iter;
	md_submodel_t	*sm;

	if ( !md || !gltex_name )
		return;

	res = g_api.GI_ResourceSearch( gltex_name );
	if ( !res )
		return;

	U_ListIterInit( &iter, &md->submodel_list );
	for ( ; ( sm = (md_submodel_t *)U_ListIterNext( &iter ) ) ; )
	{
		sm->res_gltex = res;
	}
}

static void SetupItemModel( cl_at_item_t *item )
{
	const char	*md_name = "rocket1";
	const char	*tex_override = NULL;
	char		moves_res[128];

	switch ( item->style )
	{
	case itemStyle_rocket:
		md_name = "rocket1";
		break;
	case itemStyle_rlaunch:
		md_name = "rlaunch1";
		break;
	case itemStyle_shotgun:
		md_name = "shotgun1";
		break;
	case itemStyle_chainsaw:
		md_name = "chainsaw1";
		break;
	case itemStyle_shells:
		md_name = "shells1";
		break;
	case itemStyle_health:
		md_name = "medkit1";
		break;
	case itemStyle_megahealth:
		md_name = "megahealth1";
		break;
	case itemStyle_armor:
		md_name = "armor1";
		break;
	case itemStyle_quad:
		md_name = "quad1";
		break;
	case itemStyle_key_red:
		md_name = "keycard1";
		tex_override = "gltex.keycard1.red";
		break;
	case itemStyle_key_blue:
		md_name = "keycard1";
		tex_override = "gltex.keycard1.blue";
		break;
	case itemStyle_key_yellow:
		md_name = "keycard1";
		tex_override = "gltex.keycard1.yellow";
		break;
	default:
		__warning( "unknown item style '%d'\n", item->style );
		item->ri_model.md = NULL;
		return;
	}

	sprintf( moves_res, "moves.%s", md_name );
	if ( !g_api.GI_ResourceSearch( moves_res ) )
	{
		__warning( "pickup model resource '%s' not loaded, falling back to rocket1\n", moves_res );
		md_name = "rocket1";
		tex_override = NULL;
	}

	item->ri_model.md = CL_CreateModelFromResourceName( md_name );
	CL_ModelSetMoveByName( item->ri_model.md, "base_frame" );
	if ( tex_override )
	{
		ItemOverrideSubmodelTexture( item->ri_model.md, tex_override );
	}
}

/*
  ==============================
  UnpackEventItem

  ==============================
*/
static void UnpackEventItem( cl_ati_t *atif, unique_t id, eventType type, byte_iter_t *bi )
{
	cl_at_item_t	*item;
	item = ADDR_OF_BASE( cl_at_item_t, atif, atif );	

	if ( type == eventType_client_obj_update_pos )
	{
		ByteIter_Unpack3fv( bi, item->origin );
	}
	else if ( type == eventType_client_obj_update_style )
	{		
		itemStyle	style;
		style = (itemStyle)ByteIter_Unpacki( bi );
		
		if ( style != item->style )
		{
			item->style = style;
			SetupItemModel( item );
		}
	}
	else if ( type == eventType_client_obj_update_state )
	{
		int state = ByteIter_Unpacki( bi );
		item->active = ( state != 0 ) ? true : false;
	}
	else
	{
		__warning( "unknown event %d for client item '#%u'\n", type, id );
	}
}

/*
  ==============================
  RunItem

  ==============================
*/
static void RunItem( cl_ati_t *atif )
{
	cl_at_item_t	*item;

	item = ADDR_OF_BASE( cl_at_item_t, atif, atif );		

	if ( item->style != itemStyle_none && item->active && item->ri_model.md )
	{
		fp_t		phase = (fp_t)( atif->id & 255 ) * 0.13f;
		fp_t		t = (fp_t)cl_time_begin_frame * 0.001f;
		fp_t		spin = t * 1.65f + phase;
		fp_t		bob = sinf( t * 2.8f + phase ) * 4.5f;
		fp_t		tilt = 0.0f;
		vec3d_t		pos;

		if ( item->style == itemStyle_rlaunch ||
		     item->style == itemStyle_shotgun ||
		     item->style == itemStyle_chainsaw ||
		     item->style == itemStyle_rocket ||
		     item->style == itemStyle_key_red ||
		     item->style == itemStyle_key_blue ||
		     item->style == itemStyle_key_yellow )
		{
			tilt = 0.22f;
		}

		Vec3dCopy( pos, item->origin );
		pos[1] += bob;

		Vec3dCopy( item->ri_model.ref_origin, pos );
		Matrix3SetupRotate( item->ri_model.ref_axis, 0.0f, tilt, spin );
		g_api.Render_Model( &item->ri_model );

		// Subtle color-coded halo glow & dynamic floor light for hero pickups
		{
			unsigned char hr = 220, hg = 200, hb = 150;
			fp_t lr = 0.0f, lg = 0.0f, lb = 0.0f, lval = 0.0f;
			fp_t hscale = 0.18f;

			switch ( item->style )
			{
			case itemStyle_health:
				hr = 255; hg = 90; hb = 90;
				hscale = 0.16f;
				break;
			case itemStyle_megahealth:
				hr = 80; hg = 235; hb = 255;
				lr = 0.20f; lg = 0.85f; lb = 1.0f;
				lval = 95.0f + sinf( t * 5.0f + phase ) * 15.0f;
				hscale = 0.26f;
				break;
			case itemStyle_armor:
				hr = 65; hg = 235; hb = 110;
				lr = 0.20f; lg = 0.85f; lb = 0.30f;
				lval = 80.0f;
				hscale = 0.22f;
				break;
			case itemStyle_quad:
				hr = 70; hg = 155; hb = 255;
				lr = 0.20f; lg = 0.45f; lb = 1.0f;
				lval = 125.0f + sinf( t * 6.5f + phase ) * 25.0f;
				hscale = 0.30f;
				break;
			case itemStyle_key_red:
				hr = 255; hg = 55; hb = 55;
				lr = 1.0f; lg = 0.18f; lb = 0.15f;
				lval = 85.0f;
				hscale = 0.22f;
				break;
			case itemStyle_key_blue:
				hr = 60; hg = 145; hb = 255;
				lr = 0.15f; lg = 0.45f; lb = 1.0f;
				lval = 85.0f;
				hscale = 0.22f;
				break;
			case itemStyle_key_yellow:
				hr = 255; hg = 220; hb = 55;
				lr = 1.0f; lg = 0.85f; lb = 0.15f;
				lval = 85.0f;
				hscale = 0.22f;
				break;
			default:
				hr = 255; hg = 195; hb = 110;
				hscale = 0.15f;
				break;
			}

			if ( !item->ri_halo.gltex_res )
			{
				item->ri_halo.gltex_res = g_api.GI_ResourceSearch( "gltex.fx.halo1" );
			}
			if ( item->ri_halo.gltex_res )
			{
				Vec3dCopy( item->ri_halo.origin, pos );
				item->ri_halo.rgba[0] = hr;
				item->ri_halo.rgba[1] = hg;
				item->ri_halo.rgba[2] = hb;
				item->ri_halo.rgba[3] = 200;
				item->ri_halo.width = hscale;
				item->ri_halo.height = hscale * 1.33f;
				item->ri_halo.rotate = spin * 20.0f;
				g_api.Render_Halo( &item->ri_halo );
			}

			if ( lval > 0.0f )
			{
				vec3d_t rel_min = { -112.0f, -96.0f, -112.0f };
				vec3d_t rel_max = {  112.0f,  96.0f,  112.0f };
				Vec3dCopy( item->ri_llight.origin, pos );
				Vec3dInit( item->ri_llight.color, lr, lg, lb );
				item->ri_llight.value = lval;
				Vec3dAdd( item->ri_llight.min, pos, rel_min );
				Vec3dAdd( item->ri_llight.max, pos, rel_max );
				g_api.Render_LocalLight( &item->ri_llight );
			}
		}
	}
}

/*
  ==============================
  DestroyItem

  ==============================
*/
static void DestroyItem( cl_ati_t *atif )
{
	cl_at_item_t	*item;
	item = ADDR_OF_BASE( cl_at_item_t, atif, atif );	
	FREE( item );
}

/*
  ==================================================
  create client item

  ==================================================
*/
static bool_t		ftbl_valid = false;
static cl_ati_ftbl_t	ftbl;

cl_ati_t * CL_CreateItem( unique_t id, byte_iter_t *bi )
{
	cl_at_item_t		*item;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyItem;
		ftbl.UnpackEvent = UnpackEventItem;
		ftbl.Run = RunItem;
	}

	item = NEWTYPE( cl_at_item_t );
	item->atif.ftbl = &ftbl;
	item->atif.id = id;

	item->style = itemStyle_none;
	item->active = true;

	return &item->atif;
}
