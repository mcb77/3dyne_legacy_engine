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



// CL_Debris.c

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"

#include "events.h"
#include "g_apidefs.h"
#include "lib_model.h"

typedef struct cl_at_debris_s
{
	cl_ati_t	atif;

	// private data
	debrisStyle	style;
	bool_t		is_model;
	vec3d_t		origin;
	vec3d_t		velocity;
	vec3d_t		angles;
	vec3d_t		ang_vel;
	fp_t		radius;
	bool_t		on_ground;
	msec_t		time_start;
	msec_t		next_blood;

	// render info
	ri_sprite_t	ri_sprite;
	ri_model_t	ri_model;
	md_t		md;
	md_coordsys_t	cs_root;
	md_submodel_t	submodel;
	u_list_t	sm_list;

} cl_at_debris_t;

/*
  ==============================
  RunDebris

  ==============================
*/
static void RunDebris( cl_ati_t *atif )
{
	cl_at_debris_t		*debris;
	msec_t		time_run;
	vec3d_t			grav = { 0, -1, 0 };

	debris = ADDR_OF_BASE( cl_at_debris_t, atif, atif );

	time_run = cl_time - debris->time_start;

	if ( debris->is_model )
	{
		if ( time_run < 5500 )
		{
			if ( !debris->on_ground )
			{
				fp_t		dt = cl_time_delta;
				vec3d_t		next_org, min_from, max_from, min_to, max_to;
				g_trace_t	tr;
				fp_t		r = debris->radius;

				if ( dt > 0.05f )
					dt = 0.05f;

				debris->velocity[1] -= 640.0f * dt;
				Vec3dMA( next_org, dt, debris->velocity, debris->origin );

				Vec3dInit( min_from, debris->origin[0] - r, debris->origin[1] - r, debris->origin[2] - r );
				Vec3dInit( max_from, debris->origin[0] + r, debris->origin[1] + r, debris->origin[2] + r );
				Vec3dInit( min_to,   next_org[0] - r,       next_org[1] - r,       next_org[2] - r );
				Vec3dInit( max_to,   next_org[0] + r,       next_org[1] + r,       next_org[2] + r );

				g_api.Map_TraceBB( &tr, min_from, max_from, min_to, max_to );
				if ( tr.plane )
				{
					fp_t move_s = tr.scale;
					if ( move_s < 0.0f ) move_s = 0.0f;
					if ( move_s > 1.0f ) move_s = 1.0f;

					vec3d_t delta;
					Vec3dSub( delta, next_org, debris->origin );
					Vec3dMA( debris->origin, move_s * 0.95f, delta, debris->origin );
					Vec3dMA( debris->origin, 0.5f, tr.plane->norm, debris->origin );

					fp_t vn = Vec3dDotProduct( debris->velocity, tr.plane->norm );
					if ( vn < 0.0f )
					{
						Vec3dMA( debris->velocity, -1.55f * vn, tr.plane->norm, debris->velocity );
						debris->velocity[0] *= 0.72f;
						debris->velocity[2] *= 0.72f;
						Vec3dScale( debris->ang_vel, 0.62f, debris->ang_vel );
					}

					if ( tr.plane->norm[1] > 0.7f && fabs( debris->velocity[1] ) < 55.0f )
					{
						Vec3dInit( debris->velocity, 0.0f, 0.0f, 0.0f );
						Vec3dInit( debris->ang_vel, 0.0f, 0.0f, 0.0f );
						debris->on_ground = true;
					}
				}
				else
				{
					Vec3dCopy( debris->origin, next_org );
				}

				debris->angles[0] += debris->ang_vel[0] * dt;
				debris->angles[1] += debris->ang_vel[1] * dt;
				debris->angles[2] += debris->ang_vel[2] * dt;

				// Occasional blood trail while flying fast
				if ( cl_time >= debris->next_blood && Vec3dLen( debris->velocity ) > 150.0f )
				{
					cl_ati_t *puff = CL_CreateExplosion( debris->origin, explosionStyle_blood1 );
					U_ListInsertAtHead( &cl_ati_wakeup_list, puff );
					debris->next_blood = cl_time + 150 + ( rand() % 120 );
				}
			}

			Vec3dCopy( debris->ri_model.ref_origin, debris->origin );
			Matrix3SetupRotate( debris->ri_model.ref_axis,
					    debris->angles[0] * D2R,
					    debris->angles[2] * D2R,
					    debris->angles[1] * D2R );
			g_api.Render_Model( &debris->ri_model );
			return;
		}

		atif->state = clAtiState_dead;
		return;
	}

	if ( debris->style == debrisStyle_ham1 )
	{
		if ( time_run < 2000 )
		{		
			
			Vec3dMA( debris->origin, cl_time_delta, debris->velocity, debris->origin );
			Vec3dMA( debris->velocity, cl_time_delta*256.0, grav, debris->velocity );
			
			
			Vec3dCopy( debris->ri_sprite.origin, debris->origin );
			debris->ri_sprite.rgba[0] = 255;
			debris->ri_sprite.rgba[1] = 255;
			debris->ri_sprite.rgba[2] = 255;
			debris->ri_sprite.rgba[3] = 255;
			debris->ri_sprite.width = 0.25;
			debris->ri_sprite.height = 0.25;
			debris->ri_sprite.rotate = 0;
			debris->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.fx.blood1" );
			g_api.Render_Sprite( &debris->ri_sprite );		

			return;
		}
	}
	else if ( debris->style == debrisStyle_tribalsmiliedead1 )
	{
		if ( time_run < 2000 )
		{		
			
			Vec3dMA( debris->origin, cl_time_delta, debris->velocity, debris->origin );
			Vec3dMA( debris->velocity, cl_time_delta*256.0, grav, debris->velocity );
			
			
			Vec3dCopy( debris->ri_sprite.origin, debris->origin );
			debris->ri_sprite.rgba[0] = 255;
			debris->ri_sprite.rgba[1] = 255;
			debris->ri_sprite.rgba[2] = 255;
			debris->ri_sprite.rgba[3] = 255;
			debris->ri_sprite.width = 2.0;
			debris->ri_sprite.height = 2.0*1.33;
			debris->ri_sprite.rotate = 0.0;
			debris->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.tribal_dead1" );
			g_api.Render_Sprite( &debris->ri_sprite );		

			return;
		}		
	}
	else if ( debris->style == debrisStyle_tribalsmiliedead2 )
	{
		if ( time_run < 2000 )
		{		
			
			Vec3dMA( debris->origin, cl_time_delta, debris->velocity, debris->origin );
			Vec3dMA( debris->velocity, cl_time_delta*256.0, grav, debris->velocity );
			
			
			Vec3dCopy( debris->ri_sprite.origin, debris->origin );
			debris->ri_sprite.rgba[0] = 255;
			debris->ri_sprite.rgba[1] = 255;
			debris->ri_sprite.rgba[2] = 255;
			debris->ri_sprite.rgba[3] = 255;
			debris->ri_sprite.width = 2.0;
			debris->ri_sprite.height = 2.0*1.33;
			debris->ri_sprite.rotate = 0.0;
			debris->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.tribal_dead2" );
			g_api.Render_Sprite( &debris->ri_sprite );		

			return;
		}		
	}
	else if ( debris->style == debrisStyle_tribalsmiliedead3 )
	{
		if ( time_run < 2000 )
		{		
			
			Vec3dMA( debris->origin, cl_time_delta, debris->velocity, debris->origin );
			Vec3dMA( debris->velocity, cl_time_delta*256.0, grav, debris->velocity );
			
			
			Vec3dCopy( debris->ri_sprite.origin, debris->origin );
			debris->ri_sprite.rgba[0] = 255;
			debris->ri_sprite.rgba[1] = 255;
			debris->ri_sprite.rgba[2] = 255;
			debris->ri_sprite.rgba[3] = 255;
			debris->ri_sprite.width = 2.0;
			debris->ri_sprite.height = 2.0*1.33;
			debris->ri_sprite.rotate = 0.0;
			debris->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.tribal_dead3" );
			g_api.Render_Sprite( &debris->ri_sprite );		

			return;
		}		
	}
	else if ( debris->style == debrisStyle_tribalsmiliedead4 )
	{
		if ( time_run < 2000 )
		{		
			
			Vec3dMA( debris->origin, cl_time_delta, debris->velocity, debris->origin );
			Vec3dMA( debris->velocity, cl_time_delta*256.0, grav, debris->velocity );
			
			
			Vec3dCopy( debris->ri_sprite.origin, debris->origin );
			debris->ri_sprite.rgba[0] = 255;
			debris->ri_sprite.rgba[1] = 255;
			debris->ri_sprite.rgba[2] = 255;
			debris->ri_sprite.rgba[3] = 255;
			debris->ri_sprite.width = 2.0;
			debris->ri_sprite.height = 2.0*1.33;
			debris->ri_sprite.rotate = 0.0;
			debris->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.tribal_dead4" );
			g_api.Render_Sprite( &debris->ri_sprite );		

			return;
		}		
	}

	atif->state = clAtiState_dead;

}

/*
  ==============================
  DestroyDebris

  ==============================
*/
static void DestroyDebris( cl_ati_t *atif )
{
	cl_at_debris_t		*debris;

	debris = ADDR_OF_BASE( cl_at_debris_t, atif, atif );
	if ( debris->is_model )
	{
		U_CleanUpList( &debris->sm_list, NULL );
	}
	FREE( debris );
}

/*
  ==================================================
  client debris

  ==================================================
*/
static bool_t		ftbl_valid = false;
static cl_ati_ftbl_t	ftbl;

cl_ati_t * CL_CreateDebris( vec3d_t origin, vec3d_t velocity, debrisStyle style )
{
	cl_at_debris_t		*debris;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyDebris;
		ftbl.Run = RunDebris;
	}

	debris = NEWTYPE( cl_at_debris_t );
	debris->atif.ftbl = &ftbl;

	//
	// init private data
	//

	Vec3dCopy( debris->origin, origin );
	Vec3dCopy( debris->velocity, velocity );
	debris->style = style;

	debris->time_start = cl_time;

	return &debris->atif;	
}

cl_ati_t * CL_CreateModelDebris( vec3d_t origin, vec3d_t velocity, const char *res_submd, const char *res_gltex, fp_t scale )
{
	cl_at_debris_t		*debris;
	g_resource_t		*submd_res;
	g_resource_t		*gltex_res;

	submd_res = g_api.GI_ResourceSearch( res_submd );
	if ( !submd_res )
		return NULL;
	gltex_res = res_gltex ? g_api.GI_ResourceSearch( res_gltex ) : NULL;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyDebris;
		ftbl.Run = RunDebris;
	}

	debris = NEWTYPE( cl_at_debris_t );
	debris->atif.ftbl = &ftbl;
	debris->is_model = true;

	Vec3dCopy( debris->origin, origin );
	Vec3dCopy( debris->velocity, velocity );
	Vec3dInit( debris->angles, (fp_t)( rand() % 360 ), (fp_t)( rand() % 360 ), (fp_t)( rand() % 360 ) );
	Vec3dInit( debris->ang_vel,
		   (fp_t)( ( rand() % 720 ) - 360 ),
		   (fp_t)( ( rand() % 720 ) - 360 ),
		   (fp_t)( ( rand() % 720 ) - 360 ) );

	debris->radius = scale * 0.42f;
	if ( debris->radius < 4.0f ) debris->radius = 4.0f;
	if ( debris->radius > 10.0f ) debris->radius = 10.0f;
	debris->on_ground = false;
	debris->time_start = cl_time;
	debris->next_blood = cl_time + 80 + ( rand() % 100 );

	// Build lightweight single-submodel md_t inline inside cl_at_debris_t
	U_InitList( &debris->sm_list );
	Vec3dInit( debris->submodel.origin, 0.0f, 0.0f, 0.0f );
	Vec3dInit( debris->submodel.scale, scale, scale, scale );
	debris->submodel.lat = 0.0f;
	debris->submodel.lon = 0.0f;
	debris->submodel.yaw = 0.0f;
	debris->submodel.res_submd = submd_res;
	debris->submodel.res_gltex = gltex_res;

	U_ListInsertAtHead( &debris->sm_list, &debris->submodel );
	debris->cs_root.current_move = NULL;
	debris->cs_root.child_list = NULL;
	debris->cs_root.submodel_list = &debris->sm_list;

	debris->md.cs_root = &debris->cs_root;
	debris->ri_model.md = &debris->md;

	return &debris->atif;
}
