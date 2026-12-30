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



// g_map.c
#include "g_ccmap3.h"
#include "r_gen_gl/imgcache.h"
#include "r_gen_gl/shader.h"
#include "r_fake/r_interface.h"
#include "interfaces.h"
#include "db_lightmap.h"
#include "db_shape.h"

#include "s_config.h"
#include "s_mem.h"
#include "g_blockmap.h"
#include "r_fake/g_trace.h"
/*
  ==============================
  G_NewState

  ==============================
*/
g_state_t * G_NewState( void )
{
	g_state_t *st;

	st = NEWTYPE( g_state_t );
	return st;
}
 

/*
  ==============================
  G_StateInit

  ==============================
*/
void G_StateInit( g_state_t *st )
{
//	st->map = NULL;
	st->life = NULL;
}



/*
  ==============================
  G_FreeState

  ==============================
*/
void G_FreeState( g_state_t *st )
{
	FREE( st );
}





/*
  ==================================================
  G_MapTryClassLoad

  ==================================================
*/
hmanager_t * G_MapTryClassLoad( const char *path, const char *name )
{
	hmanager_t	*hm;
	tokenstream_t	*ts;
	hobj_t		*root;
	char		tt[256];

//	printf( "path: \"%s\"\n", path );
	sprintf( tt, "%s/%s", path, name );
//	printf( "loading: %s", name );
	GC_GiveBackTime();
	
	ts = BeginTokenStream( tt );
	if ( !ts )
		return NULL;

	root = ReadClass( ts );
	if ( !root )
		return NULL;

	EndTokenStream( ts );

	hm = NewHManagerFromClass( root );

	if ( !hm )
		return NULL;
	return hm;
}


/*
  ==================================================
  G_MapTryCCMap3Load

  ==================================================
*/
ccmap3_t * G_MapTryCCMap3Load( char *path, char *name )
{
	ccmap3_t	*map;
	char		tt[256];

	sprintf( tt, "%s/%s", path, name );
	map = G_LoadCCMap3Binary( tt );
	if ( !map )
		return NULL;
	return map;
}

/*
  ==============================
  G_SpawnMap

  ==============================
*/

void G_SpawnMap( g_map_t *map, char *path )
{
	//
	// load classes
	//
	
	SHV_Printf( " ... planes\n" );
	map->planehm = G_MapTryClassLoad( path, MAP_CLASS_NAME_PLANES );

	SHV_Printf( " ... mapnodes\n" );
	map->mapnodehm = G_MapTryClassLoad( path, MAP_CLASS_NAME_MAPNODES );

	SHV_Printf( " ... texdefs\n" );
	map->texdefhm = G_MapTryClassLoad( path, MAP_CLASS_NAME_TEXDEFS );

	SHV_Printf( " ... textures\n" );
	map->texturehm = G_MapTryClassLoad( path, MAP_CLASS_NAME_TEXTURES );

	SHV_Printf( " ... visleafs\n" );
	map->visleafhm = G_MapTryClassLoad( path, MAP_CLASS_NAME_VISLEAFS );

	SHV_Printf( " ... blockmap brushes\n" );
	map->blockmaphm = G_MapTryClassLoad( path, MAP_CLASS_NAME_BLOCKMAP );

	SHV_Printf( " ... shapes\n" );
	map->shapehm = G_MapTryClassLoad( path, MAP_CLASS_NAME_SHAPES );

	if ( !map->planehm )
		__error( "plane class load failed.\n" );
	if ( !map->mapnodehm )
		__error( "mapnode class load failed.\n" );
	if ( !map->texdefhm )
		__error( "texdef class load failed.\n" );
	if ( !map->texturehm )
		__error( "texture class loaf failed.\n" );
	if ( !map->visleafhm )
		__error( "visleaf class load failed.\n" );
	if ( !map->blockmaphm )
		__error( "blockmap class load failed.\n" );
	if ( !map->shapehm ) 
		__error( "shape class load failed.\n" );

#if 0	
	LOGMSG( " volume map ...\n" );
	map->volume_ccmap3 = G_MapTryCCMap3Load( path, MAP_CCMAP3_NAME_VOLUME );
	LOGMSG( " field map ...\n" );
	map->field_ccmap3 = G_MapTryCCMap3Load( path, MAP_CCMAP3_NAME_FIELD );
	
	if ( !map->volume_ccmap3 )
		__warning( "volume binary load failed.\n" );
	if ( !map->field_ccmap3 )
		__warning( "field binary load failed.\n" );
#endif	

}

/*
  ==============================
  G_RejectMap

  ==============================
*/

void G_RejectMap( g_map_t *map )
{
	printf( "G_RejectMap: freeing classes ...\n" );

	if ( map->planehm )
	{
		HManagerDeepDestroyClass( map->planehm, HManagerGetRootClass( map->planehm ) );
		map->planehm = NULL;
	}

	if ( map->mapnodehm )
	{
		HManagerDeepDestroyClass( map->mapnodehm, HManagerGetRootClass( map->mapnodehm ) );
		map->mapnodehm = NULL;
	}

	if ( map->texdefhm )
	{
		HManagerDeepDestroyClass( map->texdefhm, HManagerGetRootClass( map->texdefhm ) );
		map->texdefhm = NULL;
	}

	if ( map->texturehm )
	{
		HManagerDeepDestroyClass( map->texturehm, HManagerGetRootClass( map->texturehm ) );
		map->texturehm = NULL;
	}

	if ( map->visleafhm )
	{
		HManagerDeepDestroyClass( map->visleafhm, HManagerGetRootClass( map->visleafhm ) );
		map->visleafhm = NULL;
	}

	if ( map->blockmaphm )
	{
		HManagerDeepDestroyClass( map->blockmaphm, HManagerGetRootClass( map->blockmaphm ) );
		map->blockmaphm = NULL;
	}	

	if ( map->shapehm )
	{
		HManagerDeepDestroyClass( map->shapehm, HManagerGetRootClass( map->shapehm ) );
		map->shapehm = NULL;
	}

	if ( map->lightdefhm )
	{
		HManagerDeepDestroyClass( map->lightdefhm, HManagerGetRootClass( map->lightdefhm ) );
		map->lightdefhm = NULL;
	}
}


/*
  ==================================================
  Material-driven hazard volumes (lava / slime / water)

  ==================================================
*/
#define G_MAX_HAZARD_MATS	( 64 )
#define G_MAX_HAZARD_VERTS	( 32 )
#define G_MAX_HAZARD_ZONES	( 256 )
#define G_MAX_HAZARD_MESHES	( 32 )

typedef struct g_hazard_mat_s
{
	char		name[64];
	hazardType	type;
	fp_t		damage;
	int		damage_interval;
	fp_t		drag;
} g_hazard_mat_t;

typedef struct g_hazard_zone_s
{
	hazardType	type;
	fp_t		damage;
	int		damage_interval;
	fp_t		drag;
	fp_t		min_x, max_x;
	fp_t		min_z, max_z;
	fp_t		floor_y, top_y, surface_y;
	int		num_verts;
	fp_t		vx[G_MAX_HAZARD_VERTS];
	fp_t		vz[G_MAX_HAZARD_VERTS];
} g_hazard_zone_t;

typedef struct g_hazard_mesh_s
{
	hazardType	type;
	fp_t		damage;
	int		damage_interval;
	fp_t		drag;
	vec3d_t		min, max;
	vec3d_t		*verts;
	int		num_tris;
} g_hazard_mesh_t;

typedef struct g_hazard_table_s
{
	int		num_zones;
	g_hazard_zone_t	zones[G_MAX_HAZARD_ZONES];
	int		num_meshes;
	g_hazard_mesh_t	meshes[G_MAX_HAZARD_MESHES];
} g_hazard_table_t;

static bool_t PointInPolyXZ( fp_t px, fp_t pz, const g_hazard_zone_t *z )
{
	int i, j;
	bool_t inside = false;

	for ( i = 0, j = z->num_verts - 1; i < z->num_verts; j = i++ )
	{
		fp_t xi = z->vx[i], zi = z->vz[i];
		fp_t xj = z->vx[j], zj = z->vz[j];

		if ( ( ( zi > pz ) != ( zj > pz ) ) &&
		     ( px < ( xj - xi ) * ( pz - zi ) / ( zj - zi ) + xi ) )
		{
			inside = inside ? false : true;
		}
	}
	return inside;
}

void G_InitHazards( g_map_t *map )
{
	tokenstream_t		*ts;
	hobj_t			*mat_root;
	hobj_search_iterator_t	iter;
	hobj_t			*obj;
	g_hazard_mat_t		mats[G_MAX_HAZARD_MATS];
	int			num_mats = 0;
	g_hazard_table_t	*tbl;

	G_CleanUpHazards( map );

	if ( !map || !map->shapehm || !map->blockmap )
		return;

	ts = BeginTokenStream( "textures/material.hobj" );
	if ( !ts )
	{
		__warning( "G_InitHazards: cannot open textures/material.hobj\n" );
		return;
	}
	mat_root = ReadClass( ts );
	EndTokenStream( ts );
	if ( !mat_root )
		return;

	InitClassSearchIterator( &iter, mat_root, "material" );
	for ( ; ( obj = SearchGetNextClass( &iter ) ) && num_mats < G_MAX_HAZARD_MATS; )
	{
		hpair_t		*p_haz = FindHPair( obj, "hazard" );
		hpair_t		*p_dmg = FindHPair( obj, "damage" );
		hpair_t		*p_int = FindHPair( obj, "damage_interval" );
		hpair_t		*p_drg = FindHPair( obj, "drag" );
		hazardType	htype = hazardType_none;
		fp_t		dmg = 0.0f;
		int		interval = 500;
		fp_t		drag = 1.0f;

		if ( p_haz )
		{
			if ( !strcmp( p_haz->value, "lava" ) )
				htype = hazardType_lava;
			else if ( !strcmp( p_haz->value, "slime" ) )
				htype = hazardType_slime;
			else if ( !strcmp( p_haz->value, "water" ) )
				htype = hazardType_water;
		}
		if ( p_dmg )
			HPairCastToFloat( &dmg, p_dmg );
		if ( p_int )
			HPairCastToInt( &interval, p_int );
		if ( p_drg )
			HPairCastToFloat( &drag, p_drg );

		if ( htype == hazardType_none && dmg <= 0.0f )
			continue;

		strncpy( mats[num_mats].name, obj->name, sizeof( mats[num_mats].name ) - 1 );
		mats[num_mats].name[sizeof( mats[num_mats].name ) - 1] = 0;
		mats[num_mats].type = htype;
		mats[num_mats].damage = dmg;
		mats[num_mats].damage_interval = ( interval > 0 ) ? interval : 500;
		mats[num_mats].drag = ( drag > 0.1f && drag <= 1.0f ) ? drag : 1.0f;
		num_mats++;
	}

	DeepDestroyClass( mat_root );

	if ( num_mats == 0 )
		return;

	tbl = NEWTYPE( g_hazard_table_t );

	InitClassSearchIterator( &iter, HManagerGetRootClass( map->shapehm ), "shape" );
	for ( ; ( obj = SearchGetNextClass( &iter ) ) && tbl->num_zones < G_MAX_HAZARD_ZONES; )
	{
		hpair_t		*p_mat;
		hobj_t		*poly;
		hpair_t		*p_num;
		int		vnum, vi, mi;
		g_hazard_mat_t	*m = NULL;
		g_hazard_zone_t	*z;
		fp_t		min_x, max_x, min_y, max_y, min_z, max_z;
		fp_t		cx = 0.0f, cz = 0.0f, surface_y;
		vec3d_t		from, to;
		g_trace_t	tr;

		p_mat = FindHPair( obj, "material" );
		if ( !p_mat )
			continue;

		for ( mi = 0; mi < num_mats; mi++ )
		{
			if ( !strcmp( p_mat->value, mats[mi].name ) )
			{
				m = &mats[mi];
				break;
			}
		}
		if ( !m )
			continue;

		poly = FindClassType( obj, "polygon" );
		if ( !poly )
			continue;

		p_num = FindHPair( poly, "num" );
		if ( !p_num )
			continue;
		HPairCastToInt( &vnum, p_num );
		if ( vnum < 3 )
			continue;
		if ( vnum > G_MAX_HAZARD_VERTS )
			vnum = G_MAX_HAZARD_VERTS;

		z = &tbl->zones[tbl->num_zones];
		memset( z, 0, sizeof( *z ) );

		min_x = min_y = min_z =  999999.0f;
		max_x = max_y = max_z = -999999.0f;
		z->num_verts = 0;

		for ( vi = 0; vi < vnum; vi++ )
		{
			char	key[16];
			hpair_t	*pv;
			vec3d_t	v;

			sprintf( key, "%d", vi );
			pv = FindHPair( poly, key );
			if ( !pv )
				break;
			HPairCastToVec3d( v, pv );

			z->vx[z->num_verts] = v[0];
			z->vz[z->num_verts] = v[2];
			z->num_verts++;

			if ( v[0] < min_x ) min_x = v[0];
			if ( v[0] > max_x ) max_x = v[0];
			if ( v[1] < min_y ) min_y = v[1];
			if ( v[1] > max_y ) max_y = v[1];
			if ( v[2] < min_z ) min_z = v[2];
			if ( v[2] > max_z ) max_z = v[2];
			cx += v[0];
			cz += v[2];
		}

		if ( z->num_verts < 3 )
			continue;

		// Only horizontal liquid/hurtfloor surfaces
		if ( ( max_y - min_y ) > 8.0f )
			continue;

		cx /= (fp_t)z->num_verts;
		cz /= (fp_t)z->num_verts;
		surface_y = 0.5f * ( min_y + max_y );

		// Trace down from just below surface_y to find a sunken pit floor without
		// accidentally starting inside a bridge hovering right above the liquid.
		Vec3dInit( from, cx, surface_y - 2.0f, cz );
		Vec3dInit( to,   cx, surface_y - 512.0f, cz );
		memset( &tr, 0, sizeof( tr ) );
		tr.surf_flags = 0xffffffff;
		G_TraceLine( map->blockmap, &tr, from, to );

		if ( tr.plane && tr.plane->norm[1] > 0.5f )
		{
			fp_t hit_y = ( surface_y - 2.0f ) - tr.nearest / tr.plane->norm[1];
			// Sunken liquid pit (safe on bridges above surface_y)
			z->floor_y = hit_y - 8.0f;
			z->top_y = surface_y;
		}
		else
		{
			// Check if surface_y itself is a solid floor (Doom-style hurtfloor)
			Vec3dInit( from, cx, surface_y + 4.0f, cz );
			Vec3dInit( to,   cx, surface_y - 4.0f, cz );
			memset( &tr, 0, sizeof( tr ) );
			tr.surf_flags = 0xffffffff;
			G_TraceLine( map->blockmap, &tr, from, to );
			if ( tr.plane && tr.plane->norm[1] > 0.5f )
			{
				z->floor_y = surface_y - 16.0f;
				z->top_y = surface_y + 6.0f;
			}
			else
			{
				z->floor_y = surface_y - 128.0f;
				z->top_y = surface_y;
			}
		}

		z->type = m->type;
		z->damage = m->damage;
		z->damage_interval = m->damage_interval;
		z->drag = m->drag;
		z->min_x = min_x;
		z->max_x = max_x;
		z->min_z = min_z;
		z->max_z = max_z;
		z->surface_y = surface_y;
		tbl->num_zones++;
	}

	// Also register static_mesh hazard surfaces (e.g. sloped molten lava/slime brooks)
	// by mapping their texture ident through textures/texture_material.hobj -> material.hobj
	if ( map->glmesh )
	{
		hobj_t	*tm_root = NULL;
		ts = BeginTokenStream( "textures/texture_material.hobj" );
		if ( ts )
		{
			tm_root = ReadClass( ts );
			EndTokenStream( ts );
		}

		if ( tm_root )
		{
			InitClassSearchIterator( &iter, HManagerGetRootClass( map->shapehm ), "shape" );
			for ( ; ( obj = SearchGetNextClass( &iter ) ) && tbl->num_meshes < G_MAX_HAZARD_MESHES; )
			{
				hpair_t		*p_tess = FindHPair( obj, "tess_name" );
				hpair_t		*p_tex, *p_tm;
				hobj_t		*glmesh;
				int		ofs_v = 0, num_v = 0, mi;
				g_hazard_mat_t	*m = NULL;
				g_hazard_mesh_t	*hm;

				if ( !p_tess || strcmp( p_tess->value, "static_mesh" ) != 0 )
					continue;
				p_tex = FindHPair( obj, "texture" );
				if ( !p_tex )
					continue;
				p_tm = FindHPair( tm_root, p_tex->value );
				if ( !p_tm )
					continue;

				for ( mi = 0; mi < num_mats; mi++ )
				{
					if ( !strcmp( p_tm->value, mats[mi].name ) )
					{
						m = &mats[mi];
						break;
					}
				}
				if ( !m )
					continue;

				glmesh = FindClassType( obj, "glmesh" );
				if ( !glmesh )
					continue;
				EasyFindInt( &ofs_v, glmesh, "ofs_vertex" );
				EasyFindInt( &num_v, glmesh, "num_vertex" );
				if ( num_v < 3 )
					continue;

				hm = &tbl->meshes[tbl->num_meshes];
				hm->type = m->type;
				hm->damage = m->damage;
				hm->damage_interval = m->damage_interval;
				hm->drag = m->drag;
				hm->verts = (vec3d_t *)&map->glmesh[ofs_v];
				hm->num_tris = num_v / 3;
				if ( FindHPair( obj, "min" ) && FindHPair( obj, "max" ) )
				{
					EasyFindVec3d( hm->min, obj, "min" );
					EasyFindVec3d( hm->max, obj, "max" );
				}
				else
				{
					int k;
					Vec3dInitBB( hm->min, hm->max, 999999.0f );
					for ( k = 0; k < num_v; k++ )
						Vec3dAddToBB( hm->min, hm->max, hm->verts[k] );
				}
				tbl->num_meshes++;
			}

			DeepDestroyClass( tm_root );
		}
	}

	SHV_Printf( " ... %d hazard zones + %d hazard meshes from textures/material.hobj\n", tbl->num_zones, tbl->num_meshes );
	map->hazards = tbl;
}

void G_CleanUpHazards( g_map_t *map )
{
	if ( map && map->hazards )
	{
		FREE( map->hazards );
		map->hazards = NULL;
	}
}

void G_TestHazard( g_map_t *map, vec3d_t min, vec3d_t max, g_hazard_info_t *out )
{
	g_hazard_table_t	*tbl;
	int			i;
	fp_t			cx, cz;
	fp_t			sx[5], sz[5];

	memset( out, 0, sizeof( *out ) );
	out->drag = 1.0f;

	if ( !map || !map->hazards )
		return;

	tbl = (g_hazard_table_t *)map->hazards;
	if ( tbl->num_zones <= 0 && tbl->num_meshes <= 0 )
		return;

	cx = 0.5f * ( min[0] + max[0] );
	cz = 0.5f * ( min[2] + max[2] );

	// Center + 4 slightly inset footprint corners
	sx[0] = cx;           sz[0] = cz;
	sx[1] = min[0] + 4.0f; sz[1] = min[2] + 4.0f;
	sx[2] = max[0] - 4.0f; sz[2] = min[2] + 4.0f;
	sx[3] = max[0] - 4.0f; sz[3] = max[2] - 4.0f;
	sx[4] = min[0] + 4.0f; sz[4] = max[2] - 4.0f;

	for ( i = 0; i < tbl->num_zones; i++ )
	{
		const g_hazard_zone_t	*z = &tbl->zones[i];
		int			p;
		bool_t			hit = false;

		if ( max[1] < z->floor_y || min[1] > z->top_y )
			continue;
		if ( max[0] < z->min_x || min[0] > z->max_x ||
		     max[2] < z->min_z || min[2] > z->max_z )
			continue;

		for ( p = 0; p < 5; p++ )
		{
			if ( PointInPolyXZ( sx[p], sz[p], z ) )
			{
				hit = true;
				break;
			}
		}
		if ( !hit )
			continue;

		// Prefer deadliest overlapping hazard (lava > slime > water)
		if ( out->type == hazardType_none ||
		     z->damage > out->damage ||
		     ( z->damage == out->damage && z->type > out->type ) )
		{
			out->type = z->type;
			out->damage = z->damage;
			out->damage_interval = z->damage_interval;
			out->drag = z->drag;
			out->surface_y = z->surface_y;
		}
	}

	// Test static_mesh liquid/lava brooks (supports sloped 3D terrain streams!)
	for ( i = 0; i < tbl->num_meshes; i++ )
	{
		const g_hazard_mesh_t	*hm = &tbl->meshes[i];
		int			t, p;
		bool_t			hit = false;
		fp_t			hit_surf_y = 0.0f;

		if ( max[0] < hm->min[0] || min[0] > hm->max[0] ||
		     max[2] < hm->min[2] || min[2] > hm->max[2] ||
		     max[1] < hm->min[1] - 48.0f || min[1] > hm->max[1] + 10.0f )
			continue;

		for ( t = 0; t < hm->num_tris && !hit; t++ )
		{
			const fp_t *v0 = hm->verts[t * 3 + 0];
			const fp_t *v1 = hm->verts[t * 3 + 1];
			const fp_t *v2 = hm->verts[t * 3 + 2];
			fp_t tmin_x = v0[0], tmax_x = v0[0];
			fp_t tmin_z = v0[2], tmax_z = v0[2];
			fp_t e1x, e1z, e2x, e2z, denom, inv_d;

			if ( v1[0] < tmin_x ) tmin_x = v1[0];
			if ( v1[0] > tmax_x ) tmax_x = v1[0];
			if ( v2[0] < tmin_x ) tmin_x = v2[0];
			if ( v2[0] > tmax_x ) tmax_x = v2[0];
			if ( max[0] < tmin_x || min[0] > tmax_x )
				continue;

			if ( v1[2] < tmin_z ) tmin_z = v1[2];
			if ( v1[2] > tmax_z ) tmax_z = v1[2];
			if ( v2[2] < tmin_z ) tmin_z = v2[2];
			if ( v2[2] > tmax_z ) tmax_z = v2[2];
			if ( max[2] < tmin_z || min[2] > tmax_z )
				continue;

			e1x = v1[0] - v0[0]; e1z = v1[2] - v0[2];
			e2x = v2[0] - v0[0]; e2z = v2[2] - v0[2];
			denom = e1x * e2z - e1z * e2x;
			if ( fabs( denom ) < 1e-4f )
				continue;
			inv_d = 1.0f / denom;

			for ( p = 0; p < 5; p++ )
			{
				fp_t px = sx[p] - v0[0];
				fp_t pz = sz[p] - v0[2];
				fp_t u = ( px * e2z - pz * e2x ) * inv_d;
				fp_t v = ( e1x * pz - e1z * px ) * inv_d;
				fp_t w = 1.0f - u - v;
				fp_t sy;

				if ( u < 0.0f || v < 0.0f || w < 0.0f )
					continue;

				sy = w * v0[1] + u * v1[1] + v * v2[1];
				if ( min[1] <= sy + 8.0f && max[1] >= sy - 48.0f )
				{
					hit = true;
					hit_surf_y = sy;
					break;
				}
			}
		}

		if ( !hit )
			continue;

		if ( out->type == hazardType_none ||
		     hm->damage > out->damage ||
		     ( hm->damage == out->damage && hm->type > out->type ) )
		{
			out->type = hm->type;
			out->damage = hm->damage;
			out->damage_interval = hm->damage_interval;
			out->drag = hm->drag;
			out->surface_y = hit_surf_y;
		}
	}
}

/*
  ==================================================
  G_InitData
  
  ==================================================
*/
void G_InitData( g_map_t *map )
{
	__named_message( " --- init game data of map ---\n" );
	G_InitBlockmap( map );
	G_InitHazards( map );
}


/*
  ==================================================
  G_CleanUpData

  ==================================================
*/
void G_CleanUpData( g_map_t *map )
{
	__named_message( " --- clean up game data from map ---\n" );

	G_CleanUpHazards( map );
	G_CleanUpBlockmap( map->blockmap );
	FREE( map->blockmap );
}


/*
  ==============================
  G_InitMap

  ==============================
*/
void G_InitMap( g_map_t *map )
{
//	g_map_t		*map;

	char		lightmap_bin[256];
	char		lightmap_class[256];
	char		lightsource_class[256];
	char		tt[256];
	char		path[256];
	tokenstream_t	*ts;

	sh_var_t		*tmp;

	INITTYPE( map, g_map_t );
	map->state = gMapState_try_init;

	SHV_Printf( "\n" );
	SHV_Printf( " --- Init Map ---\n" );

	tmp = SHP_GetVar( "gc_map" );
	SHV_Printf( "gc_map is '%s'\n", tmp->string );

	sprintf( path, "world/%s.d/fake", tmp->string );
	SHV_Printf( "path: '%s'\n", path );

	// Load per-map atmospheric settings (skybox, distance gloom, outdoor horizon mist) from ats.hobj sector
	SHP_SetVar( "r_sky", "hollow2", 0 );
	SHP_SetVar( "r_gloom", "0", 0 );
	SHP_SetVar( "r_gloom_dist", "900", 0 );
	SHP_SetVar( "r_mist", "0", 0 );
	SHP_SetVar( "r_mist_dist", "3200", 0 );
	SHP_SetVar( "r_mist_color", "0.05 0.07 0.16", 0 );
	SHP_SetVar( "r_mist_height", "0", 0 );
	{
		char		ats_path[256];
		tokenstream_t	*ats_ts;

		sprintf( ats_path, "world/%s.d/ats.hobj", tmp->string );
		ats_ts = BeginTokenStream( ats_path );
		if ( ats_ts )
		{
			hobj_t	*ats_root = ReadClass( ats_ts );
			EndTokenStream( ats_ts );
			if ( ats_root )
			{
				hobj_search_iterator_t	siter;
				hobj_t			*sec;
				InitClassSearchIterator( &siter, ats_root, "sector" );
				if ( ( sec = SearchGetNextClass( &siter ) ) )
				{
					hpair_t	*p;
					if ( ( p = FindHPair( sec, "sky" ) ) )
						SHP_SetVar( "r_sky", p->value, 0 );
					if ( ( p = FindHPair( sec, "gloom" ) ) )
						SHP_SetVar( "r_gloom", p->value, 0 );
					if ( ( p = FindHPair( sec, "gloom_dist" ) ) )
						SHP_SetVar( "r_gloom_dist", p->value, 0 );
					if ( ( p = FindHPair( sec, "mist" ) ) )
						SHP_SetVar( "r_mist", p->value, 0 );
					if ( ( p = FindHPair( sec, "mist_dist" ) ) )
						SHP_SetVar( "r_mist_dist", p->value, 0 );
					if ( ( p = FindHPair( sec, "mist_color" ) ) )
						SHP_SetVar( "r_mist_color", p->value, 0 );
					else if ( ( p = FindHPair( sec, "horizon_color" ) ) )
						SHP_SetVar( "r_mist_color", p->value, 0 );
					if ( ( p = FindHPair( sec, "mist_height" ) ) )
						SHP_SetVar( "r_mist_height", p->value, 0 );
				}
				DeepDestroyClass( ats_root );
			}
		}
	}

//	SHV_Printf( "create new game map\n" );
//	map = NEWTYPE( g_map_t );

	//
	// load multilayer defs
	//
	SHV_Printf( "load multilayer definition class\n" );
	{
		hobj_t		*root;

		ts = BeginTokenStream( "shape_config/multilayer.hobj" );
		if ( !ts )
			__error( "can't open shape_config/multilayer.hobj" );
		root = ReadClass( ts );
		EndTokenStream( ts );

	        map->multilayerhm = NewFlatHManagerFromClass( root );
	}

	// 
	// bsp classes
	//

	printf( "load map classes\n" );
	G_SpawnMap( map, path );

	printf( "setup map data\n" );
	R_InitData( map );


	//
	// load lightmap database
	//

	printf( "setup lightmap database\n" );
	
    map->lightmap_db = NEWTYPE( db_lightmap_t );
	LightmapDB_Init( map->lightmap_db );
	sprintf( lightmap_bin, "%s/%s", path, MAP_BIN_NAME_LIGHTMAP );
	sprintf( lightmap_class, "%s/%s", path, MAP_CLASS_NAME_LIGHTMAP );
	sprintf( lightsource_class, "%s/%s", path, "_light_source.hobj" );
	LightmapDB_Load( map->lightmap_db, lightmap_bin, lightmap_class, lightsource_class  );
	//
	// init shape database
	//
	
	printf( "setup shape database\n" );
	map->shape_db = NEWTYPE( db_shape_t );
	ShapeDB_Init( map->shape_db );

	//
	// load glmesh binary
	//
	{
		int		filesize;
		ib_file_t	*h;

		sprintf( tt, "%s/%s", path, MAP_BIN_NAME_GLMESH );
		h = IB_Open( tt );
		if ( !h )
			__error( "can't open glmesh binary\n" );
		
		filesize = IB_GetSize( h );
		map->glmesh = (unsigned char *)NEWBYTES( filesize );
		IB_Read( map->glmesh, filesize, 1, h );
		IB_Close( h );		
	}
	
	//
	// render stuff
	//

	printf( "setup subimage cache\n" );
	map->imgcache = IC_NewMgr( 128, 128, 64+32 );
	printf( "setup shader manager\n" );
	map->shader_mgr = Shader_NewMgr();

	printf( "setup shapes\n" );
	R_SetupShapes( map );

	R_InitGLResources();

	SHV_Printf( "\n" );
	SHV_Printf( "setup tesselation ...\n" );

	// sort the shapes into the bsp tree
	R_SetupShapeRefs();	// render3.c
	SHV_Printf( "\n" );

	G_InitData( map );

	R_AllShapesLoadLightmaps();

	SHV_Printf( "\n" );
	SHV_Printf( " --- Init Map done ---\n" );


	map->state = gMapState_is_init;
//	return map;
}


/*
  ==============================
  G_CleanUpMap

  ==============================
*/
void G_CleanUpMap( g_map_t *map )
{
	SHV_Printf( "\n" );
	SHV_Printf( " --- Clean Up Map ---\n" );	
	G_CleanUpData( map );
	R_CleanUpData( map );

	// clean up imgcache
	IC_MgrCleanUp( map->imgcache );
	IC_FreeMgr( map->imgcache );

	// clean up lightmap db
	SHV_Printf( " clean up lightmap database\n" );
	LightmapDB_CleanUp( map->lightmap_db );
	FREE( map->lightmap_db );
    
    
	// clean up shape db
	SHV_Printf( " clean up shape database\n" );
	ShapeDB_CleanUp( map->shape_db );
	FREE( map->shape_db );

	// todo: clean up map classes and binarys
	G_RejectMap( map );

	map->state = gMapState_none;

	SHV_Printf( "\n" );
	SHV_Printf( " --- Clean Up Map done ---\n" );	
}
