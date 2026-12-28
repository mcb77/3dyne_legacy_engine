/*
 * 3dyne Legacy Engine GPL Source Code
 *
 * Client-side renderer for placed Doom/Quake enemy monsters:
 *   - Trooper / Berserker / Heavy: class-skinned testguyX with attached 3D weapon & animations
 *   - Imp: custom Blender horned hell-fiend (imp1.d) with hover bob & fiery telegraph glow
 *   - Full 3D bloody gibs + spinning dropped weapon debris on overkill!
 */

// cl_atmonster.cpp

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"
#include "events.h"
#include "lib_hobj.h"
#include "lib_model.h"

typedef struct cl_at_monster_s
{
	cl_ati_t		atif;

	monsterStyle		style;
	bool_t			has_ipo;
	vec3d_t			ipo1;
	vec3d_t			ipo2;
	vec3d_t			origin;
	fp_t			lon;
	int			move_flags;

	ri_model_t		ri_model;
	ri_halo_t		ri_halo;
	ri_local_light_t	ri_llight;

	int			model_anim;
	bool_t			model_attacking;
	int			pain_variant;
	bool_t			was_pain;
	bool_t			gibbed_spawned;
} cl_at_monster_t;

static void MonsterSetupModel( cl_at_monster_t *mon )
{
	if ( mon->style == monsterStyle_none )
		return;

	if ( mon->style == monsterStyle_imp )
	{
		if ( g_api.GI_ResourceSearch( "moves.imp1" ) )
		{
			mon->ri_model.md = CL_CreateModelFromResourceName( "imp1" );
			CL_ModelSetMoveByName( mon->ri_model.md, "base_frame" );
		}
		else
		{
			mon->ri_model.md = CL_CreateModelFromResourceName( "testguy1" );
			CL_ModelSetMoveByName( mon->ri_model.md, "base_frame" );
		}
		return;
	}

	// Humanoid classes (trooper, berserker, heavy) use animated testguyX + class skin + 3D weapon
	if ( !g_api.GI_ResourceSearch( "moves.testguyX" ) )
	{
		mon->ri_model.md = CL_CreateModelFromResourceName( "testguy1" );
		CL_ModelSetMoveByName( mon->ri_model.md, "base_frame" );
		return;
	}

	mon->ri_model.md = CL_CreateModelFromResourceName( "testguyX" );
	CL_ModelSetMoveByName( mon->ri_model.md, "base_frame" );
	mon->model_anim = 0;
	mon->model_attacking = false;

	// Apply class-specific armor skin & optional Heavy juggernaut scale
	{
		const char *skin_name = "gltex.testguyX.trooper";
		fp_t scale_mult = 1.0f;
		if ( mon->style == monsterStyle_berserker )
		{
			skin_name = "gltex.testguyX.berserker";
		}
		else if ( mon->style == monsterStyle_heavy )
		{
			skin_name = "gltex.testguyX.heavy";
			scale_mult = 1.12f;
		}

		g_resource_t *skin_res = g_api.GI_ResourceSearch( skin_name );
		if ( !skin_res )
			skin_res = g_api.GI_ResourceSearch( "gltex.testguyX.skin" );

		u_list_iter_t iter;
		md_submodel_t *sm;
		U_ListIterInit( &iter, &mon->ri_model.md->submodel_list );
		for ( ; ( sm = (md_submodel_t *)U_ListIterNext( &iter ) ) ; )
		{
			if ( skin_res )
				sm->res_gltex = skin_res;
			if ( scale_mult != 1.0f )
			{
				Vec3dScale( sm->scale, scale_mult, sm->scale );
				Vec3dScale( sm->origin, scale_mult, sm->origin );
			}
		}
	}

	// Attach class 3D weapon to right_wrist
	{
		const char *w_sub = "submd.shotgun1.main";
		const char *w_tex = "gltex.shotgun1.skin";
		if ( mon->style == monsterStyle_berserker )
		{
			w_sub = "submd.chainsaw1.main";
			w_tex = "gltex.chainsaw1.skin";
		}
		else if ( mon->style == monsterStyle_heavy )
		{
			w_sub = "submd.rlaunch1.main";
			w_tex = "gltex.rlaunch1.skin";
		}

		g_resource_t *r_sub = g_api.GI_ResourceSearch( w_sub );
		g_resource_t *r_tex = g_api.GI_ResourceSearch( w_tex );
		if ( r_sub )
		{
			u_list_iter_t cs_iter;
			md_coordsys_t *cs;
			U_ListIterInit( &cs_iter, &mon->ri_model.md->coordsys_list );
			for ( ; ( cs = (md_coordsys_t *)U_ListIterNext( &cs_iter ) ) ; )
			{
				hpair_t *np = FindHPair( cs->coordsys_obj, "name" );
				if ( np && !strcmp( np->value, "right_wrist" ) )
				{
					md_submodel_t *wsm = NEWTYPE( md_submodel_t );
					wsm->res_submd = r_sub;
					wsm->res_gltex = r_tex;
					if ( mon->style == monsterStyle_heavy )
					{
						Vec3dInit( wsm->scale, -42.0f, 42.0f, 42.0f );
						Vec3dInit( wsm->origin, -1.5f, -4.0f, 10.5f );
						wsm->yaw = 90.0f;
						wsm->lat = -25.0f;
						wsm->lon = -90.0f;
					}
					else if ( mon->style == monsterStyle_berserker )
					{
						Vec3dInit( wsm->scale, 46.0f, 46.0f, 46.0f );
						Vec3dInit( wsm->origin, -2.0f, -6.0f, 13.0f );
						wsm->yaw = 0.0f;
						wsm->lat = -25.0f;
						wsm->lon = -90.0f;
					}
					else
					{
						Vec3dInit( wsm->scale, 46.0f, 46.0f, 46.0f );
						Vec3dInit( wsm->origin, -1.0f, -3.5f, 11.0f );
						wsm->yaw = 0.0f;
						wsm->lat = -25.0f;
						wsm->lon = -90.0f;
					}
					MD_CoordsysInsertSubmodel( cs, wsm );
					break;
				}
			}
		}
	}
}

static void MonsterSpawnGibs( cl_at_monster_t *mon )
{
	static const struct {
		const char *submd;
		const char *gltex;
		fp_t scale;
		fp_t y_ofs;
	} gib_specs[] = {
		{ "submd.gibs.gib_skull",   "gltex.gibs.skin", 14.0f,  10.0f },
		{ "submd.gibs.gib_ribcage", "gltex.gibs.skin", 18.0f,  -6.0f },
		{ "submd.gibs.gib_bone",    "gltex.gibs.skin", 16.0f, -14.0f },
		{ "submd.gibs.gib_bone",    "gltex.gibs.skin", 15.0f,  -8.0f },
		{ "submd.gibs.gib_meat",    "gltex.gibs.skin", 15.0f,  -4.0f },
		{ "submd.gibs.gib_meat",    "gltex.gibs.skin", 14.0f, -16.0f },
		{ "submd.gibs.gib_meat",    "gltex.gibs.skin", 13.0f,   4.0f },
	};
	int i, n = (int)( sizeof( gib_specs ) / sizeof( gib_specs[0] ) );

	for ( i = 0; i < n; i++ )
	{
		vec3d_t pos, vel;
		pos[0] = mon->origin[0] + (fp_t)( ( rand() % 24 ) - 12 );
		pos[1] = mon->origin[1] + gib_specs[i].y_ofs;
		pos[2] = mon->origin[2] + (fp_t)( ( rand() % 24 ) - 12 );

		vel[0] = (fp_t)( ( rand() % 380 ) - 190 );
		vel[1] = 170.0f + (fp_t)( rand() % 220 );
		vel[2] = (fp_t)( ( rand() % 380 ) - 190 );

		cl_ati_t *d = CL_CreateModelDebris( pos, vel, gib_specs[i].submd, gib_specs[i].gltex, gib_specs[i].scale );
		if ( d )
			U_ListInsertAtHead( &cl_ati_wakeup_list, d );
	}

	// Send held weapon spinning through the air for humanoid enemies!
	if ( mon->style != monsterStyle_imp )
	{
		const char *w_sub = "submd.shotgun1.main";
		const char *w_tex = "gltex.shotgun1.skin";
		fp_t w_sc = 40.0f;
		if ( mon->style == monsterStyle_berserker )
		{
			w_sub = "submd.chainsaw1.main";
			w_tex = "gltex.chainsaw1.skin";
		}
		else if ( mon->style == monsterStyle_heavy )
		{
			w_sub = "submd.rlaunch1.main";
			w_tex = "gltex.rlaunch1.skin";
			w_sc = 36.0f;
		}
		vec3d_t wpos, wvel;
		Vec3dCopy( wpos, mon->origin );
		wvel[0] = (fp_t)( ( rand() % 260 ) - 130 );
		wvel[1] = 220.0f + (fp_t)( rand() % 140 );
		wvel[2] = (fp_t)( ( rand() % 260 ) - 130 );
		cl_ati_t *wd = CL_CreateModelDebris( wpos, wvel, w_sub, w_tex, w_sc );
		if ( wd )
			U_ListInsertAtHead( &cl_ati_wakeup_list, wd );
	}

	// Blood cloud bursts
	for ( i = 0; i < 4; i++ )
	{
		vec3d_t v;
		v[0] = mon->origin[0] + randomf() * 24.0f;
		v[1] = mon->origin[1] + randomf() * 24.0f;
		v[2] = mon->origin[2] + randomf() * 24.0f;
		cl_ati_t *expl = CL_CreateExplosion( v, explosionStyle_blood1 );
		U_ListInsertAtHead( &cl_ati_wakeup_list, expl );
	}
}

/*
  ==============================
  UnpackEventMonster
  ==============================
*/
static void UnpackEventMonster( cl_ati_t *atif, unique_t id, eventType type, byte_iter_t *bi )
{
	cl_at_monster_t *mon = ADDR_OF_BASE( cl_at_monster_t, atif, atif );

	if ( type == eventType_client_obj_update_ipo )
	{
		ByteIter_Unpack3fv( bi, mon->ipo1 );
		ByteIter_Unpack3fv( bi, mon->ipo2 );
		mon->has_ipo = true;
	}
	else if ( type == eventType_client_obj_update_angles )
	{
		mon->lon = ByteIter_Unpackf( bi );
		(void)ByteIter_Unpackf( bi );
		(void)ByteIter_Unpackf( bi );
	}
	else if ( type == eventType_client_obj_update_style )
	{
		monsterStyle st = (monsterStyle)ByteIter_Unpacki( bi );
		if ( st != mon->style )
		{
			mon->style = st;
			MonsterSetupModel( mon );
		}
	}
	else if ( type == eventType_client_obj_update_move )
	{
		mon->move_flags = ByteIter_Unpacki( bi );
	}
	else
	{
		__warning( "unknown event %d for client monster '#%u'\n", type, id );
	}
}

/*
  ==============================
  RunMonster
  ==============================
*/
static void RunMonster( cl_ati_t *atif )
{
	cl_at_monster_t *mon = ADDR_OF_BASE( cl_at_monster_t, atif, atif );

	if ( !mon->has_ipo || !mon->ri_model.md )
		return;

	// Smooth client-side interpolation
	{
		fp_t scale = 1.0f;
		vec3d_t delta;
		if ( cl_sv_time_delta > 0.0001f )
		{
			scale = cl_sv_time / cl_sv_time_delta;
			if ( scale < 0.0f ) scale = 0.0f;
			if ( scale > 1.0f ) scale = 1.0f;
		}
		Vec3dSub( delta, mon->ipo2, mon->ipo1 );
		Vec3dMA( mon->origin, scale, delta, mon->ipo1 );
	}

	bool_t is_dead = ( mon->move_flags & monsterMove_dead ) ? true : false;
	bool_t is_gibbed = ( mon->move_flags & monsterMove_gibbed ) ? true : false;
	bool_t is_pain = ( mon->move_flags & monsterMove_pain ) ? true : false;
	bool_t is_windup = ( mon->move_flags & monsterMove_windup ) ? true : false;
	bool_t is_attack = ( mon->move_flags & monsterMove_attack ) ? true : false;
	bool_t is_walk = ( mon->move_flags & monsterMove_walk ) ? true : false;

	if ( is_gibbed )
	{
		if ( !mon->gibbed_spawned )
		{
			mon->gibbed_spawned = true;
			MonsterSpawnGibs( mon );
		}
		return; // gibbed body is completely obliterated
	}

	if ( mon->style == monsterStyle_imp )
	{
		fp_t t = (fp_t)cl_time_begin_frame * 0.001f;
		fp_t phase = (fp_t)( atif->id & 255 ) * 0.17f;
		vec3d_t pos;
		Vec3dCopy( pos, mon->origin );

		fp_t pitch = 0.0f;
		fp_t roll = 0.0f;
		if ( is_dead )
		{
			pos[1] -= 8.0f;
			pitch = 1.45f; // tumbled onto floor
			roll = 0.5f;
		}
		else
		{
			pos[1] += sinf( t * 3.4f + phase ) * 6.5f;
			if ( is_windup || is_attack )
				pitch = -0.25f; // menacing forward lunge
			else if ( is_pain )
				pitch = 0.35f;
		}

		Vec3dCopy( mon->ri_model.ref_origin, pos );
		Matrix3SetupRotate( mon->ri_model.ref_axis, roll, pitch, mon->lon * D2R );
		g_api.Render_Model( &mon->ri_model );

		// Fiery attack telegraph dynamic light & halo while winding up/attacking!
		if ( !is_dead && ( is_windup || is_attack ) )
		{
			vec3d_t lmin = { -140.0f, -120.0f, -140.0f };
			vec3d_t lmax = {  140.0f,  120.0f,  140.0f };
			Vec3dCopy( mon->ri_llight.origin, pos );
			Vec3dInit( mon->ri_llight.color, 1.0f, 0.72f, 0.15f );
			mon->ri_llight.value = 165.0f;
			Vec3dAdd( mon->ri_llight.min, pos, lmin );
			Vec3dAdd( mon->ri_llight.max, pos, lmax );
			g_api.Render_LocalLight( &mon->ri_llight );

			if ( is_windup )
			{
				if ( !mon->ri_halo.gltex_res )
					mon->ri_halo.gltex_res = g_api.GI_ResourceSearch( "gltex.fx.halo1" );
				if ( mon->ri_halo.gltex_res )
				{
					fp_t fwd_x = sinf( mon->lon * D2R );
					fp_t fwd_z = cosf( mon->lon * D2R );
					Vec3dCopy( mon->ri_halo.origin, pos );
					mon->ri_halo.origin[0] += fwd_x * 18.0f;
					mon->ri_halo.origin[2] += fwd_z * 18.0f;
					mon->ri_halo.rgba[0] = 255;
					mon->ri_halo.rgba[1] = 175;
					mon->ri_halo.rgba[2] = 45;
					mon->ri_halo.rgba[3] = 230;
					mon->ri_halo.width = 0.30f;
					mon->ri_halo.height = 0.30f * 1.33f;
					mon->ri_halo.rotate = t * 90.0f;
					g_api.Render_Halo( &mon->ri_halo );
				}
			}
		}
		return;
	}

	// Humanoid animation state machine (testguyX)
	if ( is_pain && !mon->was_pain )
	{
		mon->pain_variant = rand() & 1;
	}
	mon->was_pain = is_pain;

	int desired_anim = 1; // idle
	if ( is_dead )
		desired_anim = 4;
	else if ( is_pain )
		desired_anim = mon->pain_variant ? 6 : 5;
	else if ( is_walk )
		desired_anim = 2;

	bool_t show_attack_arm = ( !is_dead && !is_pain && ( is_windup || is_attack ) ) ? true : false;

	if ( desired_anim != mon->model_anim || show_attack_arm != mon->model_attacking )
	{
		CL_ModelSetMoveByName( mon->ri_model.md, "base_frame" );
		if ( desired_anim == 4 )
			CL_ModelSetMoveByName( mon->ri_model.md, "dead" );
		else if ( desired_anim == 6 )
			CL_ModelSetMoveByName( mon->ri_model.md, "pain2" );
		else if ( desired_anim == 5 )
			CL_ModelSetMoveByName( mon->ri_model.md, "pain1" );
		else if ( desired_anim == 2 )
			CL_ModelSetMoveByName( mon->ri_model.md, "run1" );
		else
			CL_ModelSetMoveByName( mon->ri_model.md, "idle" );

		if ( show_attack_arm )
			CL_ModelSetMoveByName( mon->ri_model.md, "attack_arm" );

		mon->model_anim = desired_anim;
		mon->model_attacking = show_attack_arm;
	}

	Vec3dCopy( mon->ri_model.ref_origin, mon->origin );
	if ( mon->style == monsterStyle_heavy )
		mon->ri_model.ref_origin[1] += is_dead ? 19.0f : -16.5f;
	else
		mon->ri_model.ref_origin[1] += is_dead ? 18.4f : -21.6f;

	Matrix3SetupRotate( mon->ri_model.ref_axis, 0.0f, 0.0f, mon->lon * D2R );
	g_api.Render_Model( &mon->ri_model );

	// Subtle red/amber telegraph flash during attack windup!
	if ( !is_dead && is_windup )
	{
		if ( !mon->ri_halo.gltex_res )
			mon->ri_halo.gltex_res = g_api.GI_ResourceSearch( "gltex.fx.halo1" );
		if ( mon->ri_halo.gltex_res )
		{
			fp_t fwd_x = sinf( mon->lon * D2R );
			fp_t fwd_z = cosf( mon->lon * D2R );
			Vec3dCopy( mon->ri_halo.origin, mon->origin );
			mon->ri_halo.origin[0] += fwd_x * 18.0f;
			mon->ri_halo.origin[1] += 4.0f;
			mon->ri_halo.origin[2] += fwd_z * 18.0f;
			mon->ri_halo.rgba[0] = 255;
			mon->ri_halo.rgba[1] = 110;
			mon->ri_halo.rgba[2] = 40;
			mon->ri_halo.rgba[3] = 200;
			mon->ri_halo.width = 0.24f;
			mon->ri_halo.height = 0.24f * 1.33f;
			mon->ri_halo.rotate = 0.0f;
			g_api.Render_Halo( &mon->ri_halo );
		}
	}
}

static void DestroyMonster( cl_ati_t *atif )
{
	cl_at_monster_t *mon = ADDR_OF_BASE( cl_at_monster_t, atif, atif );
	FREE( mon );
}

/*
  ==================================================
  CL_CreateMonster
  ==================================================
*/
static bool_t		ftbl_valid = false;
static cl_ati_ftbl_t	ftbl;

cl_ati_t * CL_CreateMonster( unique_t id, byte_iter_t *bi )
{
	cl_at_monster_t *mon;

	if ( ftbl_valid == false )
	{
		ftbl_valid = true;
		INITTYPE( &ftbl, cl_ati_ftbl_t );

		ftbl.Destroy = DestroyMonster;
		ftbl.UnpackEvent = UnpackEventMonster;
		ftbl.Run = RunMonster;
	}

	mon = NEWTYPE( cl_at_monster_t );
	mon->atif.ftbl = &ftbl;
	mon->atif.id = id;
	mon->style = monsterStyle_none;

	return &mon->atif;
}
