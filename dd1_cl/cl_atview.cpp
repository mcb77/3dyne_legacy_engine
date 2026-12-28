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



// cl_atview.c

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"

#include "events.h"
#include "lib_hobj.h"
#include "lib_model.h"

#include "hud_player.h"

#ifdef win32_x86
#include <stdlib.h>
//static float randomf() {
//  return float(rand()) / RAND_MAX;
//}

#endif

typedef struct cl_at_view_s
{
	cl_ati_t	atif;
	
	msec_t		time_nickname;

	// event from server
	bool_t		u_style_mask;
	viewStyle	u_style;

	bool_t		u_angles_mask;
	fp_t		u_lon, u_lat, u_yaw;

	bool_t		u_pos_mask;
	vec3d_t		u_pos;

	bool_t		u_ipo_mask;
	vec3d_t		u_ipo1;
	vec3d_t		u_ipo2;

       	bool_t		u_move_mask;	// for player views
	playerMove	u_move;

	// spectator angle modulation
	fp_t		lon, lat, yaw;

	// ipo
	vec3d_t		ipo1;
	vec3d_t		ipo2;

	vec3d_t		origin;

	// render info      

	ri_view_t	ri_view;
	ri_sprite_t	ri_sprite;
	ri_model_t	ri_model;
	ri_local_light_t ri_quad_light;
	md_submodel_t	*weapon_sm;
	int		model_kind;
	int		model_anim;
	int		model_weapon;
	bool_t		model_attacking;
	int		pain_variant;
	bool_t		was_pain;
	bool_t		gibbed_this_death;

	// player hud
	hud_player_t	hud;

} cl_at_view_t;


/*
  ==============================
  UnpackEventView

  ==============================
*/
static void UnpackEventView( cl_ati_t *atif, unique_t id, eventType type, byte_iter_t *bi )
{
	cl_at_view_t	*view;

//	__named_message( "\n" );

	view = ADDR_OF_BASE( cl_at_view_t, atif, atif );	
	
	if ( type == eventType_client_obj_update_ipo )
	{
		view->u_ipo_mask = true;
		ByteIter_Unpack3fv( bi, view->u_ipo1 );
		ByteIter_Unpack3fv( bi, view->u_ipo2 );
	}
	else if ( type == eventType_client_obj_update_style )
	{
		view->u_style_mask = true;
		view->u_style = (viewStyle)ByteIter_Unpacki( bi );
	}
	else if ( type == eventType_client_obj_update_angles )
	{
		view->u_angles_mask = true;
		view->u_lon = ByteIter_Unpackf( bi );
		view->u_lat = ByteIter_Unpackf( bi );
		view->u_yaw = ByteIter_Unpackf( bi );
	}
	else if ( type == eventType_client_obj_update_pos )
	{
		view->u_pos_mask = true;
		ByteIter_Unpack3fv( bi, view->u_pos );
	}
	else if ( type == eventType_client_obj_update_move )
	{
		view->u_move_mask = true;
		view->u_move = (playerMove)ByteIter_Unpacki( bi );
	}
	else if ( type == eventType_client_obj_update_nickname )
	{
		char	tmp[CL_SV_PLAYER_NICKNAME_SIZE];
		
		ByteIter_Unpacknbv( bi, tmp, CL_SV_PLAYER_NICKNAME_SIZE );
		
		if ( strcmp( tmp, view->hud.nickname ) )
		{
			strncpy( view->hud.nickname, tmp, CL_SV_PLAYER_NICKNAME_SIZE-1 );
			view->time_nickname = cl_time;
		}
	}
	else if ( type == eventType_client_obj_update_hud )
	{
		int	tmp;
		int	p_style, p_seq;

		tmp = ByteIter_Unpacki( bi );
		if ( tmp != view->hud.health )
		{
			view->hud.health = tmp;
			view->hud.time_health = cl_time;
		}

		tmp = ByteIter_Unpacki( bi );
		if ( tmp != view->hud.numfrag )
		{
			view->hud.numfrag = tmp;
			view->hud.time_numfrag = cl_time;
		}

		view->hud.armor = ByteIter_Unpacki( bi );
		view->hud.quad_sec = ByteIter_Unpacki( bi );
		view->hud.keys = ByteIter_Unpacki( bi );
		view->hud.ammo_rockets = ByteIter_Unpacki( bi );
		view->hud.ammo_shells = ByteIter_Unpacki( bi );
		p_style = ByteIter_Unpacki( bi );
		p_seq = ByteIter_Unpacki( bi );
		if ( p_seq != view->hud.pickup_seq )
		{
			view->hud.pickup_seq = p_seq;
			view->hud.last_pickup_style = p_style;
			if ( p_style != itemStyle_none )
			{
				view->hud.time_pickup = cl_time;
			}
		}
	}

	else
	{
		__warning( "unknown event for client object '#%u'\n", id );
	}
}

/*
  ==============================
  RunView

  ==============================
*/
static void RunView( cl_ati_t *atif )
{
	cl_at_view_t	*view;

//	__named_message( "\n" );

	view = ADDR_OF_BASE( cl_at_view_t, atif, atif );	

	if( view->u_style_mask )
	{
		view->u_style_mask = false;

		// if style is changed from none to player init the player hud
		if ( view->ri_view.style == viewStyle_none &&
		     view->u_style == viewStyle_player )
		{
			HUD_PlayerInit( &view->hud );
		}
		view->ri_view.style = view->u_style;
	}

	if ( view->u_pos_mask )
	{
		view->u_pos_mask = false;
//		Vec3dCopy( view->ri_view.origin, view->u_pos );
		Vec3dCopy( view->origin, view->u_pos );
	}

	if ( view->u_angles_mask )
	{
		view->u_angles_mask = false;
		view->lon = view->u_lon;
		view->lat = view->u_lat;
		view->yaw = view->u_yaw;
	}

	if ( view->u_ipo_mask )
	{
		view->u_ipo_mask = false;
		Vec3dCopy( view->ipo1, view->u_ipo1 );
		Vec3dCopy( view->ipo2, view->u_ipo2 );
	}

	if ( cl_time - view->time_nickname < 1000 )
	{
//		__named_message( "player nickname: '%s'\n", view->nickname );
	}

	//
	// if spectator modulate angles
	//
	if ( view->ri_view.style == viewStyle_spectator )
	{
		view->ri_view.lon = view->lon+sin(((cl_time_begin_frame%10000)/10000.0)*2*M_PI)*2.5;
		view->ri_view.lat = view->lat+sin(((cl_time_begin_frame%15000)/15000.0)*2*M_PI)*2.5;;
		view->ri_view.yaw = view->yaw;	
	}


	//
	// do ipo
	//
	if ( view->ri_view.style == viewStyle_player )
	{
		fp_t		scale;
		vec3d_t		delta;
		vec3d_t		origin;

//		Vec3dPrint( view->ipo1 );
//		Vec3dPrint( view->ipo2 );

		scale = (cl_sv_time)/(cl_sv_time_delta);

//		printf( "scale: %f\n", scale );

		Vec3dSub( delta, view->ipo2, view->ipo1 );
		Vec3dMA( origin, scale, delta, view->ipo1 );

//		Vec3dCopy( view->ri_view.origin, origin );
//		Vec3dCopy( view->ri_sprite.origin, origin );
		Vec3dCopy( view->origin, origin );
	}
	
	
	//
	// special player view
	//
	if ( view->ri_view.style == viewStyle_player )
	{

		vec3d_t		kill_center;

		if ( !( view->u_move & playerMove_dead ) )
		{
			view->gibbed_this_death = false;
		}

		if ( CL_ProxyKillBoxMapTestPoint( view->origin, kill_center ) )
		{
			vec3d_t		shock_dir;
			cl_ati_t	*debris;
			cl_ati_t	*expl;
			int		i;
			
			Vec3dSub( shock_dir, view->origin, kill_center );
			Vec3dUnify( shock_dir );

			for ( i = 0; i < 10; i++ )
			{
				vec3d_t		v;
				v[0] = 256.0*((rand()%1000)/1000.0+0.5)*shock_dir[0];
				v[1] = 256.0*((rand()%1000)/1000.0+0.5)*shock_dir[1];
				v[2] = 256.0*((rand()%1000)/1000.0+0.5)*shock_dir[2];

//				Vec3dScale( v, 256.0, shock_dir );

				debris = CL_CreateDebris( view->origin, v, debrisStyle_ham1 );
				U_ListInsertAtHead( &cl_ati_wakeup_list, debris );
			}

			sh_var_t *var_tg_gib = g_api.SH_GetVar( "cl_testguy" );
			bool_t use_tg_gib = ( var_tg_gib && var_tg_gib->ivalue ) ? true : false;
			if ( ( view->u_move & playerMove_tribaldead ) && !use_tg_gib )
			{
				for ( i = 0; i < 4; i++ )
				{
					vec3d_t		v;
					v[0] = 64.0*((rand()%1000)/1000.0+0.5)*shock_dir[0];
					v[1] = 64.0*((rand()%1000)/1000.0+0.5)*shock_dir[1];
					v[2] = 64.0*((rand()%1000)/1000.0+0.5)*shock_dir[2];
					
					
					debris = CL_CreateDebris( view->origin, v, (debrisStyle)(debrisStyle_tribalsmiliedead1+i) );
					U_ListInsertAtHead( &cl_ati_wakeup_list, debris );				
				}				
			}
			else if ( ( view->u_move & playerMove_tribaldead ) && use_tg_gib && !view->gibbed_this_death )
			{
				static const struct {
					const char *submd;
					const char *gltex;
					fp_t scale;
					fp_t y_ofs;
				} gib_specs[] = {
					// testguyX 3D armor pieces
					{ "submd.testguyX.head",            "gltex.testguyX.skin", 16.0f,  10.0f },
					{ "submd.testguyX.torso",           "gltex.testguyX.skin", 26.0f,  -8.0f },
					{ "submd.testguyX.left_upper_arm",  "gltex.testguyX.skin", 18.0f,  -4.0f },
					{ "submd.testguyX.right_upper_arm", "gltex.testguyX.skin", 18.0f,  -4.0f },
					{ "submd.testguyX.left_upper_leg",  "gltex.testguyX.skin", 21.0f, -26.0f },
					{ "submd.testguyX.right_upper_leg", "gltex.testguyX.skin", 21.0f, -26.0f },
					{ "submd.testguyX.left_foot",       "gltex.testguyX.skin", 16.0f, -44.0f },
					{ "submd.testguyX.right_foot",      "gltex.testguyX.skin", 16.0f, -44.0f },
					// Custom Blender 3D bloody gib chunks
					{ "submd.gibs.gib_skull",           "gltex.gibs.skin",     13.0f,   8.0f },
					{ "submd.gibs.gib_ribcage",         "gltex.gibs.skin",     18.0f, -10.0f },
					{ "submd.gibs.gib_bone",            "gltex.gibs.skin",     16.0f, -18.0f },
					{ "submd.gibs.gib_meat",            "gltex.gibs.skin",     14.0f, -12.0f },
					{ "submd.gibs.gib_meat",            "gltex.gibs.skin",     13.0f, -20.0f },
				};
				int num_gibs = (int)( sizeof( gib_specs ) / sizeof( gib_specs[0] ) );

				view->gibbed_this_death = true;
				for ( i = 0; i < num_gibs; i++ )
				{
					vec3d_t pos, vel;
					pos[0] = view->origin[0] + (fp_t)( ( rand() % 20 ) - 10 );
					pos[1] = view->origin[1] + gib_specs[i].y_ofs;
					pos[2] = view->origin[2] + (fp_t)( ( rand() % 20 ) - 10 );

					vel[0] = shock_dir[0] * ( 180.0f + ( rand() % 180 ) ) + (fp_t)( ( rand() % 260 ) - 130 );
					vel[1] = 160.0f + (fp_t)( rand() % 220 );
					vel[2] = shock_dir[2] * ( 180.0f + ( rand() % 180 ) ) + (fp_t)( ( rand() % 260 ) - 130 );

					debris = CL_CreateModelDebris( pos, vel, gib_specs[i].submd, gib_specs[i].gltex, gib_specs[i].scale );
					if ( debris )
					{
						U_ListInsertAtHead( &cl_ati_wakeup_list, debris );
					}
				}

				// Also send the bot's held weapon spinning through the air!
				{
					const char *w_sub = "submd.rlaunch1.main";
					const char *w_tex = "gltex.rlaunch1.skin";
					fp_t w_sc = 34.0f;
					if ( view->u_move & playerMove_weapon_shotgun )
					{
						w_sub = "submd.shotgun1.main";
						w_tex = "gltex.shotgun1.skin";
						w_sc = 40.0f;
					}
					else if ( view->u_move & playerMove_weapon_chainsaw )
					{
						w_sub = "submd.chainsaw1.main";
						w_tex = "gltex.chainsaw1.skin";
						w_sc = 40.0f;
					}
					vec3d_t wpos, wvel;
					Vec3dCopy( wpos, view->origin );
					wpos[1] -= 10.0f;
					wvel[0] = shock_dir[0] * 160.0f + (fp_t)( ( rand() % 200 ) - 100 );
					wvel[1] = 220.0f + (fp_t)( rand() % 140 );
					wvel[2] = shock_dir[2] * 160.0f + (fp_t)( ( rand() % 200 ) - 100 );
					cl_ati_t *wd = CL_CreateModelDebris( wpos, wvel, w_sub, w_tex, w_sc );
					if ( wd )
					{
						U_ListInsertAtHead( &cl_ati_wakeup_list, wd );
					}
				}
			}
			
			for ( i = 0; i < 3; i++ )
			{
				vec3d_t	v;
				v[0] = view->origin[0] + randomf()*32.0;
				v[1] = view->origin[1] + randomf()*32.0;
				v[2] = view->origin[2] + randomf()*32.0;
//				Vec3dPrint( v );
				expl = CL_CreateExplosion( v, explosionStyle_blood1 );
				U_ListInsertAtHead( &cl_ati_wakeup_list, expl );
			}

			// if player is hurt during a jump draw some extra gfx
			if ( view->u_move & playerMove_jump )
			{
				expl = CL_CreateExplosion( view->origin, explosionStyle_stardust );
				U_ListInsertAtHead( &cl_ati_wakeup_list, expl );
			}					

//			printf( " ======================== in proxy killbox ============\n" );
		}
		
		
	
		{
			// render info sprite
			view->ri_sprite.rgba[0] = 255;
			view->ri_sprite.rgba[1] = 255;
			view->ri_sprite.rgba[2] = 255;
			view->ri_sprite.rgba[3] = 255;
			view->ri_sprite.width = 2.0;
			view->ri_sprite.height = 2.0*1.33;
			view->ri_sprite.rotate = 0;
			if ( view->u_move & playerMove_dead )
			{
				view->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.dead" );
				
			}
			else if ( view->u_move & playerMove_pain )
			{
				view->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.pain" );
				
			}
			else if ( view->u_move & playerMove_attack )
			{
				view->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.attack" );
			}
			else if ( view->u_move & playerMove_jump )
			{
				view->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.jump" );
			}
			else
			{
				view->ri_sprite.gltex_res = g_api.GI_ResourceSearch( "gltex.smilie.nice" );
			}
			//
			// draw player only if not the local view is bound
			//


			if ( !view->ri_view.take_view )
			{
				sh_var_t *var_testguy = g_api.SH_GetVar( "cl_testguy" );
				bool_t use_testguy = ( var_testguy && var_testguy->ivalue ) ? true : false;

				// On overkill gibs (tribaldead), hide the intact body while the debris flies!
				// (Also trigger testguyX 3D gibs here if server marked tribaldead before client killbox matched.)
				if ( ( view->u_move & playerMove_tribaldead ) && use_testguy && !view->gibbed_this_death )
				{
					static const struct {
						const char *submd;
						const char *gltex;
						fp_t scale;
						fp_t y_ofs;
					} gib_specs[] = {
						{ "submd.testguyX.head",            "gltex.testguyX.skin", 16.0f,  10.0f },
						{ "submd.testguyX.torso",           "gltex.testguyX.skin", 26.0f,  -8.0f },
						{ "submd.testguyX.left_upper_arm",  "gltex.testguyX.skin", 18.0f,  -4.0f },
						{ "submd.testguyX.right_upper_arm", "gltex.testguyX.skin", 18.0f,  -4.0f },
						{ "submd.testguyX.left_upper_leg",  "gltex.testguyX.skin", 21.0f, -26.0f },
						{ "submd.testguyX.right_upper_leg", "gltex.testguyX.skin", 21.0f, -26.0f },
						{ "submd.testguyX.left_foot",       "gltex.testguyX.skin", 16.0f, -44.0f },
						{ "submd.testguyX.right_foot",      "gltex.testguyX.skin", 16.0f, -44.0f },
						{ "submd.gibs.gib_skull",           "gltex.gibs.skin",     13.0f,   8.0f },
						{ "submd.gibs.gib_ribcage",         "gltex.gibs.skin",     18.0f, -10.0f },
						{ "submd.gibs.gib_bone",            "gltex.gibs.skin",     16.0f, -18.0f },
						{ "submd.gibs.gib_meat",            "gltex.gibs.skin",     14.0f, -12.0f },
						{ "submd.gibs.gib_meat",            "gltex.gibs.skin",     13.0f, -20.0f },
					};
					int num_gibs = (int)( sizeof( gib_specs ) / sizeof( gib_specs[0] ) );
					int gi;

					view->gibbed_this_death = true;
					for ( gi = 0; gi < num_gibs; gi++ )
					{
						vec3d_t pos, vel;
						pos[0] = view->origin[0] + (fp_t)( ( rand() % 20 ) - 10 );
						pos[1] = view->origin[1] + gib_specs[gi].y_ofs;
						pos[2] = view->origin[2] + (fp_t)( ( rand() % 20 ) - 10 );

						vel[0] = (fp_t)( ( rand() % 360 ) - 180 );
						vel[1] = 160.0f + (fp_t)( rand() % 220 );
						vel[2] = (fp_t)( ( rand() % 360 ) - 180 );

						cl_ati_t *d = CL_CreateModelDebris( pos, vel, gib_specs[gi].submd, gib_specs[gi].gltex, gib_specs[gi].scale );
						if ( d )
						{
							U_ListInsertAtHead( &cl_ati_wakeup_list, d );
						}
					}
				}

				if ( view->u_move & playerMove_tribaldead )
				{
					// don't draw the intact player, gib debris is flying
				}
				else
				{
					if ( use_testguy )
					{
						int desired_kind = ( var_testguy->ivalue == 2 ) ? 2 : 1;
						if ( desired_kind == 1 && !g_api.GI_ResourceSearch( "moves.testguyX" ) )
							desired_kind = 2;

						if ( !view->ri_model.md || view->model_kind != desired_kind )
						{
							const char *md_name = ( desired_kind == 2 ) ? "testguy1" : "testguyX";
							view->ri_model.md = CL_CreateModelFromResourceName( md_name );
							CL_ModelSetMoveByName( view->ri_model.md, "base_frame" );
							view->model_kind = desired_kind;
							view->model_anim = 0;
							view->weapon_sm = NULL;
							view->model_weapon = -1;

							// Attach a dynamic weapon submodel to right_wrist for testguyX!
							if ( desired_kind == 1 )
							{
								u_list_iter_t cs_iter;
								md_coordsys_t *cs;
								U_ListIterInit( &cs_iter, &view->ri_model.md->coordsys_list );
								for ( ; ( cs = (md_coordsys_t *)U_ListIterNext( &cs_iter ) ) ; )
								{
									hpair_t *np = FindHPair( cs->coordsys_obj, "name" );
									if ( np && !strcmp( np->value, "right_wrist" ) )
									{
										md_submodel_t *wsm = NEWTYPE( md_submodel_t );
										wsm->res_submd = g_api.GI_ResourceSearch( "submd.rlaunch1.main" );
										wsm->res_gltex = g_api.GI_ResourceSearch( "gltex.rlaunch1.skin" );
										if ( wsm->res_submd )
										{
											MD_CoordsysInsertSubmodel( cs, wsm );
											view->weapon_sm = wsm;
										}
										else
										{
											FREE( wsm );
										}
										break;
									}
								}
							}
						}

						// Sync held 3D weapon model on testguyX's right hand
						if ( view->weapon_sm )
						{
							int desired_w = 0;
							if ( view->u_move & playerMove_weapon_shotgun )
								desired_w = 1;
							else if ( view->u_move & playerMove_weapon_chainsaw )
								desired_w = 2;

							if ( desired_w != view->model_weapon )
							{
								g_resource_t *r_sub = NULL;
								g_resource_t *r_tex = NULL;
								if ( desired_w == 1 )
								{
									r_sub = g_api.GI_ResourceSearch( "submd.shotgun1.main" );
									r_tex = g_api.GI_ResourceSearch( "gltex.shotgun1.skin" );
								}
								else if ( desired_w == 2 )
								{
									r_sub = g_api.GI_ResourceSearch( "submd.chainsaw1.main" );
									r_tex = g_api.GI_ResourceSearch( "gltex.chainsaw1.skin" );
								}
								if ( !r_sub )
								{
									r_sub = g_api.GI_ResourceSearch( "submd.rlaunch1.main" );
									r_tex = g_api.GI_ResourceSearch( "gltex.rlaunch1.skin" );
									desired_w = 0;
								}

								view->weapon_sm->res_submd = r_sub;
								view->weapon_sm->res_gltex = r_tex;
								if ( desired_w == 0 )
								{
									// Rocket launcher: muzzle +X after yaw=90; lon=-90 aims +Z forward, lat=-25 levels during elbow bend
									Vec3dInit( view->weapon_sm->scale, -38.0f, 38.0f, 38.0f );
									Vec3dInit( view->weapon_sm->origin, -1.5f, -4.0f, 10.0f );
									view->weapon_sm->yaw = 90.0f;
									view->weapon_sm->lat = -25.0f;
									view->weapon_sm->lon = -90.0f;
								}
								else if ( desired_w == 1 )
								{
									// Shotgun: held at hip/ready in right hand
									Vec3dInit( view->weapon_sm->scale, 46.0f, 46.0f, 46.0f );
									Vec3dInit( view->weapon_sm->origin, -1.0f, -3.5f, 11.0f );
									view->weapon_sm->yaw = 0.0f;
									view->weapon_sm->lat = -25.0f;
									view->weapon_sm->lon = -90.0f;
								}
								else
								{
									// GUCCI Chainsaw: menacing forward carry in right hand
									Vec3dInit( view->weapon_sm->scale, 46.0f, 46.0f, 46.0f );
									Vec3dInit( view->weapon_sm->origin, -2.0f, -6.0f, 13.0f );
									view->weapon_sm->yaw = 0.0f;
									view->weapon_sm->lat = -25.0f;
									view->weapon_sm->lon = -90.0f;
								}
								view->model_weapon = desired_w;
							}
						}

						fp_t dx = view->ipo2[0] - view->ipo1[0];
						fp_t dz = view->ipo2[2] - view->ipo1[2];
						bool_t is_dead = ( view->u_move & playerMove_dead ) ? true : false;
						bool_t is_pain = ( view->u_move & playerMove_pain ) ? true : false;
						bool_t is_jump = ( view->u_move & playerMove_jump ) ? true : false;
						bool_t is_attack = ( !is_dead && !is_pain && ( view->u_move & playerMove_attack ) ) ? true : false;
						bool_t is_moving = ( !is_dead && ( dx*dx + dz*dz > 0.25f ) ) ? true : false;

						if ( is_pain && !view->was_pain )
						{
							view->pain_variant = ( rand() & 1 );
						}
						view->was_pain = is_pain;

						int desired_anim = 1; // idle
						if ( is_dead )
							desired_anim = 4; // dead
						else if ( is_pain )
							desired_anim = view->pain_variant ? 6 : 5; // pain2 or pain1
						else if ( is_jump )
							desired_anim = 3; // jump
						else if ( is_moving )
							desired_anim = 2; // run

						if ( desired_anim != view->model_anim || is_attack != view->model_attacking )
						{
							CL_ModelSetMoveByName( view->ri_model.md, "base_frame" );
							if ( view->model_kind == 1 )
							{
								if ( desired_anim == 4 )
									CL_ModelSetMoveByName( view->ri_model.md, "dead" );
								else if ( desired_anim == 6 )
									CL_ModelSetMoveByName( view->ri_model.md, "pain2" );
								else if ( desired_anim == 5 )
									CL_ModelSetMoveByName( view->ri_model.md, "pain1" );
								else if ( desired_anim == 3 )
									CL_ModelSetMoveByName( view->ri_model.md, "jump" );
								else if ( desired_anim == 2 )
									CL_ModelSetMoveByName( view->ri_model.md, "run1" );
								else
									CL_ModelSetMoveByName( view->ri_model.md, "idle" );

								if ( is_attack )
								{
									CL_ModelSetMoveByName( view->ri_model.md, "attack_arm" );
								}
							}
							else if ( desired_anim == 2 || desired_anim == 3 )
							{
								CL_ModelSetMoveByName( view->ri_model.md, "run1_lower_part" );
								CL_ModelSetMoveByName( view->ri_model.md, "run1_upper_part" );
							}
							view->model_anim = desired_anim;
							view->model_attacking = is_attack;
						}

						Vec3dCopy( view->ri_model.ref_origin, view->origin );
						if ( view->model_kind == 1 )
						{
							// Alive floor is origin.y - 64; dead rel_min.y shrinks to -24
							view->ri_model.ref_origin[1] += is_dead ? 18.4f : -21.6f;
							Matrix3SetupRotate( view->ri_model.ref_axis, 0.0, 0.0, view->lon * D2R );
						}
						else if ( is_dead )
						{
							view->ri_model.ref_origin[1] -= 14.0f;
							Matrix3SetupRotate( view->ri_model.ref_axis, 0.0, -90.0f * D2R, view->lon * D2R );
						}
						else
						{
							view->ri_model.ref_origin[1] -= 18.0f;
							Matrix3SetupRotate( view->ri_model.ref_axis, 0.0, 0.0, view->lon * D2R );
						}
						g_api.Render_Model( &view->ri_model );
					}
					else
					{
						Vec3dCopy( view->ri_sprite.origin, view->origin );
						g_api.Render_Sprite( &view->ri_sprite );
					}
				}
			}
			
			view->hud.di_face.gltex = view->ri_sprite.gltex_res;

			// Quad Damage pulsing blue glow on any player carrying Quad!
			if ( view->u_move & playerMove_quad )
			{
				vec3d_t q_min = { -160.0f, -128.0f, -160.0f };
				vec3d_t q_max = {  160.0f,  128.0f,  160.0f };
				Vec3dCopy( view->ri_quad_light.origin, view->origin );
				Vec3dInit( view->ri_quad_light.color, 0.25f, 0.50f, 1.0f );
				view->ri_quad_light.value = 150.0f;
				Vec3dAdd( view->ri_quad_light.min, view->origin, q_min );
				Vec3dAdd( view->ri_quad_light.max, view->origin, q_max );
				g_api.Render_LocalLight( &view->ri_quad_light );
			}
		}



		//
		// draw hud only on local view
		//

		if ( view->ri_view.take_view )
		{
			view->hud.hazard_flags = view->u_move & ( playerMove_lava | playerMove_slime | playerMove_water );
			HUD_PlayerDraw( &view->hud );
		}

		if ( cl_num_hud < CL_MAX_HUD )
		{
			cl_huds[cl_num_hud++] = &view->hud;
		}
	}
		

	// render info view
	view->ri_view.id = atif->id;	
	view->ri_view.take_view = false;
	Vec3dCopy( view->ri_view.origin, view->origin );
	g_api.Render_View( &view->ri_view );
	

//	view->time_rel += cl_time_delta;
}

/*
  ==============================
  DestroyView

  ==============================
*/
static void DestroyView( cl_ati_t *atif )
{
	cl_at_view_t	*view;

	view = ADDR_OF_BASE( cl_at_view_t, atif, atif );	
	FREE( view );
}

/*
  ==================================================
  client view

  ==================================================
*/
static bool_t		ftbl_valid = false;
static cl_ati_ftbl_t	ftbl;

cl_ati_t * CL_CreateView( unique_t id, byte_iter_t *bi )
{
	cl_at_view_t		*view;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyView;
		ftbl.UnpackEvent = UnpackEventView;
		ftbl.Run = RunView;
	}

	view = NEWTYPE( cl_at_view_t );
	view->atif.ftbl = &ftbl;
	view->atif.id = id;

	// init private data
	
	// view needs nothing special from byte_iter event ...

	return &view->atif;
}
