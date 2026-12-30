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



// g_blockmap.c

#include "render.h"
#include "r_interfaces.h"

#include "g_blockmap.h"
#include "lib_container.h"
#include "lib_bezier.h"
#include "mesh.h"
#include "shape_util.h"
#include "trify.h"
//#include "g_mapdefs.h"

/*
  ==================================================
  Blockmap hash stuff

  ==================================================
*/

/*
  ==============================
  G_NewBlockmap

  ==============================
*/

blockmap_t * G_NewBlockmap( void )
{
	blockmap_t	*map;
	
	map = NEWTYPE( blockmap_t );
	return map;
}


/*
  ==============================
  G_FreeBlockmap

  ==============================
*/

void G_FreeBlockmap( blockmap_t *map )
{
	FREE( map );
}


/*
  ==============================
  G_CalcBlockmapHashkey

  ==============================
*/

int G_CalcBlockmapHashkey( ivec3d_t pos )
{
	int		key;

	key = pos[0] + (pos[1]<<3) + (pos[2]<<6);
	key &= (BLOCKMAP_HASHSIZE-1);
	
	return key;
}

/*
  ==============================
  G_FindMapblock

  ==============================
*/
mapblock_t * G_FindMapblock( blockmap_t *map, ivec3d_t pos )
{
	int		key;
	mapblock_t	*block;

	key = G_CalcBlockmapHashkey( pos );
	
	for ( block = map->hash[key]; block ; block=block->next )
	{
		if ( block->pos[0] == pos[0] &&
		     block->pos[1] == pos[1] &&
		     block->pos[2] == pos[2] )
		{
			return block;
		}
	}

	return NULL;
}


/*
  ==============================
  G_InsertMapblock

  ==============================
*/
void G_InsertMapblock( blockmap_t *map, mapblock_t *block )
{
	int		key;

	key = G_CalcBlockmapHashkey( block->pos );

	block->next = map->hash[key];
	map->hash[key] = block;

	map->mapblocknum++;
}


/*
  ==============================
  G_RemoveMapblock

  ==============================
*/
void G_RemoveMapblock( blockmap_t *map, mapblock_t *block )
{
	int		key;
	mapblock_t		*b, *bnext, *head;

	key = G_CalcBlockmapHashkey( block->pos );
	head = NULL;
	for ( b = map->hash[key]; b ; b=bnext )
	{
		bnext = b->next;
		if ( b == block )
		{
			map->mapblocknum--;
			continue;
		}
		b->next = head;
		head = b;
	}
	map->hash[key] = head;
}



/*
  ==================================================
  Blockmap linknode stuff

  ==================================================
*/

/*
  ==============================
  G_NewBlockmapLinknode

  ==============================
*/

static int	linknodenum = 0;

mapln_t * G_NewBlockmapLinknode( void )
{
	mapln_t		*n;

	n = NEWTYPE( mapln_t );
	linknodenum++;
	return n;
}

/*
  ==============================
  G_FreeBlockmapLinknode

  ==============================
*/

void G_FreeBlockmapLinknode( mapln_t *n )
{
	linknodenum--;
	FREE( n );
}

/*
  ==============================
  G_InsertLN

  ==============================
*/
void G_InsertLN( mapln_t *prev, mapln_t *next, mapln_t *insert )
{
	prev->nextb = insert;
	insert->prevb = prev;

	next->prevb = insert;
	insert->nextb = next;
}

/*
  ==============================
  G_RemoveLN

  ==============================
*/
void G_RemoveLN( mapln_t *n )
{
	n->prevb->nextb = n->nextb;
	n->nextb->prevb = n->prevb;
	n->prevb = NULL;
	n->nextb = NULL;
}



/*
  ==================================================
  Mapblock stuff

  ==================================================
*/

/*
  ==============================
  G_NewMapblock

  ==============================
*/
mapblock_t * G_NewMapblock( ivec3d_t pos )
{
	mapblock_t	*block;

	block = NEWTYPE( mapblock_t );
	
	IVec3dCopy( block->pos, pos );

	block->head.prevb = NULL;
	block->head.nextb = &block->tail;
	block->tail.nextb = NULL;
	block->tail.prevb = &block->head;

//	printf( "head.prevb %p, head.nextb %p, tail.nextb %p, tail.prevb %p\n", 
//		block->head.prevb, block->head.nextb, block->tail.nextb, block->tail.prevb );

	return block;
}

/*
  ==============================
  G_FreeMapblock

  ==============================
*/
void G_FreeMapblock( mapblock_t *block )
{
	FREE( block );
}

/*
  ==============================
  G_GiveMapblock

  ==============================
*/
mapblock_t * G_GiveMapblock( blockmap_t *map, ivec3d_t pos )
{
	mapblock_t	*block;

	block = G_FindMapblock( map, pos );
	
	if ( block )
		return block;

	// if block does not exist create it
	block = G_NewMapblock( pos );
	G_InsertMapblock( map, block );

	return block;
}

/*
  ==============================
  G_CalcBlockmapUnits

  ==============================
*/
void G_IVec3dToBlockmapUnits( ivec3d_t out, ivec3d_t in )
{
#if 0
	out[0] = (int)floor( 1.0*in[0]/MAPBLOCK_SIZE );      
	out[1] = (int)floor( 1.0*in[1]/MAPBLOCK_SIZE );
	out[2] = (int)floor( 1.0*in[2]/MAPBLOCK_SIZE );
#else
//	out[0] = in[0] / MAPBLOCK_SIZE;
//	out[1] = in[1] / MAPBLOCK_SIZE;
//	out[2] = in[2] / MAPBLOCK_SIZE;
	IVec3dUnitSnap( out, in, MAPBLOCK_SIZE );
#endif
}

/*
  ==============================
  G_InsertLNIntoMapblock

  ==============================
*/
void G_InsertLNIntoMapblock( mapblock_t *block, mapln_t *n )
{
//	printf( "prev: %p, next: %p\n", &block->head, block->head.nextb );
	G_InsertLN( &block->head, block->head.nextb, n );
}


/*
  ==================================================
  Curved surface (csurf) collision facets

  Extrudes each tessellated csurf quad (or triangle pair
  for non-planar quads) into a thin beveled convex prism
  and links it into the standard blockmap.
  ==================================================
*/

#define CSURF_COLLIDE_LOD		( 7 )
#define CSURF_COLLIDE_THICKNESS		( 6.0f )
#define CSURF_COLLIDE_MAX_ORDER		( 16 )
#define CSURF_COLLIDE_MAX_PLANES	( 16 )

static void AddUniqueBevelPlane( vec3d_t norms[], fp_t dists[], int *pnum,
				 fp_t nx, fp_t ny, fp_t nz, fp_t dist )
{
	int		i;
	vec3d_t		n = { nx, ny, nz };

	if ( *pnum >= CSURF_COLLIDE_MAX_PLANES )
		return;

	for ( i = 0; i < *pnum; i++ )
	{
		if ( Vec3dDotProduct( norms[i], n ) > 0.999f &&
		     fabs( dists[i] - dist ) < 0.05f )
		{
			return;
		}
	}

	Vec3dCopy( norms[*pnum], n );
	dists[*pnum] = dist;
	(*pnum)++;
}

static bool_t AddCSurfPolygonPrism( blockmap_t *blockmap, const vec3d_t pts[], int num_pts,
				    const vec3d_t front_norm )
{
	vec3d_t		norms[CSURF_COLLIDE_MAX_PLANES];
	fp_t		dists[CSURF_COLLIDE_MAX_PLANES];
	int		planenum = 0;
	int		i, j;
	vec3d_t		min3, max3;
	vec3d_t		center = { 0.0f, 0.0f, 0.0f };
	mapobject_t	*mapobj;

	if ( num_pts < 3 || num_pts > 4 )
		return false;

	// Compute polygon centroid and extruded prism AABB
	Vec3dInitBB( min3, max3, 999999.9f );
	for ( i = 0; i < num_pts; i++ )
	{
		vec3d_t		back_pt;

		center[0] += pts[i][0];
		center[1] += pts[i][1];
		center[2] += pts[i][2];

		Vec3dAddToBB( min3, max3, (fp_t *)pts[i] );
		Vec3dMA( back_pt, -CSURF_COLLIDE_THICKNESS, (fp_t *)front_norm, (fp_t *)pts[i] );
		Vec3dAddToBB( min3, max3, back_pt );
	}
	center[0] /= (fp_t)num_pts;
	center[1] /= (fp_t)num_pts;
	center[2] /= (fp_t)num_pts;

	// Plane 0: front surface plane (kept first so ties favor the smooth surface normal)
	{
		fp_t d_front = Vec3dDotProduct( (fp_t *)front_norm, (fp_t *)pts[0] );
		for ( i = 1; i < num_pts; i++ )
		{
			fp_t d = Vec3dDotProduct( (fp_t *)front_norm, (fp_t *)pts[i] );
			if ( d > d_front )
				d_front = d;
		}
		Vec3dCopy( norms[planenum], (fp_t *)front_norm );
		dists[planenum] = d_front;
		planenum++;

		// Plane 1: back plane extruded CSURF_COLLIDE_THICKNESS behind the surface
		norms[planenum][0] = -front_norm[0];
		norms[planenum][1] = -front_norm[1];
		norms[planenum][2] = -front_norm[2];
		dists[planenum] = -d_front + CSURF_COLLIDE_THICKNESS;
		planenum++;
	}

	// Edge planes pointing outward from polygon centroid
	for ( i = 0; i < num_pts; i++ )
	{
		int		next = ( i + 1 ) % num_pts;
		vec3d_t		edge, en, to_center;
		fp_t		elen, nlen, edist;

		Vec3dSub( edge, (fp_t *)pts[next], (fp_t *)pts[i] );
		elen = Vec3dLen( edge );
		if ( elen < 0.01f )
			continue;

		Vec3dCrossProduct( en, edge, (fp_t *)front_norm );
		nlen = Vec3dLen( en );
		if ( nlen < 0.0001f )
			continue;
		Vec3dScale( en, 1.0f / nlen, en );

		// Orient edge plane outward (polygon centroid must have negative signed distance)
		Vec3dSub( to_center, center, (fp_t *)pts[i] );
		if ( Vec3dDotProduct( en, to_center ) > 0.0f )
		{
			Vec3dFlip( en, en );
		}

		edist = Vec3dDotProduct( en, (fp_t *)pts[i] );
		// Ensure all polygon vertices are on or inside this edge plane
		for ( j = 0; j < num_pts; j++ )
		{
			fp_t d = Vec3dDotProduct( en, (fp_t *)pts[j] );
			if ( d > edist )
				edist = d;
		}
		AddUniqueBevelPlane( norms, dists, &planenum, en[0], en[1], en[2], edist );
	}

	if ( planenum < 5 )
		return false;

	// Axial bounding-box bevel planes (prevents swept AABBs from snagging on slanted prism edges)
	AddUniqueBevelPlane( norms, dists, &planenum,  1.0f,  0.0f,  0.0f,  max3[0] );
	AddUniqueBevelPlane( norms, dists, &planenum, -1.0f,  0.0f,  0.0f, -min3[0] );
	AddUniqueBevelPlane( norms, dists, &planenum,  0.0f,  1.0f,  0.0f,  max3[1] );
	AddUniqueBevelPlane( norms, dists, &planenum,  0.0f, -1.0f,  0.0f, -min3[1] );
	AddUniqueBevelPlane( norms, dists, &planenum,  0.0f,  0.0f,  1.0f,  max3[2] );
	AddUniqueBevelPlane( norms, dists, &planenum,  0.0f,  0.0f, -1.0f, -min3[2] );

	mapobj = G_NewBlockmapObject( planenum );
	IVec3dRint( mapobj->min, min3 );
	IVec3dRint( mapobj->max, max3 );
	for ( i = 0; i < 3; i++ )
	{
		mapobj->min[i] -= 16;
		mapobj->max[i] += 16;
	}

	for ( i = 0; i < planenum; i++ )
	{
		for ( j = 0; j < 3; j++ )
		{
			if ( norms[i][j] == -0.0f )
				norms[i][j] = 0.0f;
		}
		Vec3dCopy( mapobj->planes[i].norm, norms[i] );
		mapobj->planes[i].dist = dists[i];
		mapobj->planes[i].surf_flags = BM_SURF_MAP_WALL;
	}

	G_BlockmapLinkObject( blockmap, mapobj );
	U_ListInsertAtHead( &blockmap->obj_list, mapobj );
	return true;
}

static bool_t AddCSurfTriPrism( blockmap_t *blockmap, const vec3d_t a, const vec3d_t b, const vec3d_t c )
{
	vec3d_t		ab, ac, norm;
	fp_t		len;
	vec3d_t		tri[3];

	// Orient front normal as (ac x ab) to match shapelight's -(du x dv) = dv x du
	Vec3dSub( ab, (fp_t *)b, (fp_t *)a );
	Vec3dSub( ac, (fp_t *)c, (fp_t *)a );
	Vec3dCrossProduct( norm, ac, ab );
	len = Vec3dLen( norm );
	if ( len < 0.01f )
		return false;
	Vec3dScale( norm, 1.0f / len, norm );

	Vec3dCopy( tri[0], (fp_t *)a );
	Vec3dCopy( tri[1], (fp_t *)b );
	Vec3dCopy( tri[2], (fp_t *)c );
	return AddCSurfPolygonPrism( blockmap, tri, 3, norm );
}

static int G_InitBlockmapCSurfs( blockmap_t *blockmap, g_map_t *map )
{
	hobj_search_iterator_t	iter;
	hobj_t			*shape;
	int			csurf_count = 0;
	int			facet_count = 0;

	if ( !map->shapehm )
		return 0;

	InitClassSearchIterator( &iter, HManagerGetRootClass( map->shapehm ), "shape" );
	for ( ; ( shape = SearchGetNextClass( &iter ) ); )
	{
		hpair_t			*pair;
		hobj_t			*csurf;
		hobj_t			*texdef0;
		int			u_order, v_order;
		int			u_lod, v_lod;
		int			u, v;
		bool_t			u_straight = false;
		bool_t			v_straight = false;
		vec3d_t			pts[CSURF_COLLIDE_MAX_ORDER][CSURF_COLLIDE_MAX_ORDER];
		surface_ctrl_t		*sc;
		surface_points_t	*sm;

		pair = FindHPair( shape, "tess_name" );
		if ( !pair || strcmp( pair->value, "csurf" ) != 0 )
			continue;

		// Skip non-solid translucent multilayer patches (depthmask 0, e.g. banners/clouds/flares)
		texdef0 = FindClassType( shape, "uv_texdef0" );
		if ( texdef0 && map->multilayerhm )
		{
			hpair_t *ident_pair = FindHPair( texdef0, "ident" );
			if ( ident_pair )
			{
				hobj_t *ml = HManagerSearchClassName( map->multilayerhm, ident_pair->value );
				if ( ml )
				{
					hpair_t *dm = FindHPair( ml, "depthmask" );
					if ( dm && !strcmp( dm->value, "0" ) )
						continue;
				}
			}
		}

		csurf = FindClassType( shape, "csurf" );
		if ( !csurf )
			continue;

		EasyFindInt( &u_order, csurf, "upointnum" );
		EasyFindInt( &v_order, csurf, "vpointnum" );
		if ( u_order < 2 || u_order >= CSURF_COLLIDE_MAX_ORDER ||
		     v_order < 2 || v_order >= CSURF_COLLIDE_MAX_ORDER )
		{
			continue;
		}

		sc = NewBezierSurface( u_order, v_order );
		for ( u = 0; u < u_order; u++ )
		{
			for ( v = 0; v < v_order; v++ )
			{
				char key[32];
				sprintf( key, "u%d_v%d", u, v );
				EasyFindVec3d( pts[u][v], csurf, key );
				SetSurfaceCtrlPoint( sc, u, v, pts[u][v] );
			}
		}

		if ( u_order <= 2 )
		{
			u_straight = true;
		}
		else if ( u_order == 3 )
		{
			for ( v = 0; v < v_order; v++ )
			{
				if ( !Vec3dCheckColinear( pts[0][v], pts[2][v], pts[1][v] ) )
					break;
			}
			if ( v == v_order )
				u_straight = true;
		}

		if ( v_order <= 2 )
		{
			v_straight = true;
		}
		else if ( v_order == 3 )
		{
			for ( u = 0; u < u_order; u++ )
			{
				if ( !Vec3dCheckColinear( pts[u][0], pts[u][2], pts[u][1] ) )
					break;
			}
			if ( u == u_order )
				v_straight = true;
		}

		// EvalBezierSurfaceVec3d transposes (u, v): u_lod samples ctrl_v, v_lod samples ctrl_u
		u_lod = v_straight ? 2 : CSURF_COLLIDE_LOD;
		v_lod = u_straight ? 2 : CSURF_COLLIDE_LOD;

		sm = EvalSurfacePoints( sc, u_lod, v_lod );

		for ( v = 0; v < v_lod - 1; v++ )
		{
			for ( u = 0; u < u_lod - 1; u++ )
			{
				vec3d_t p00, p10, p11, p01;
				vec3d_t du, dv, norm;
				fp_t nlen;

				GetSurfacePoint( sm, u,     v,     p00 );
				GetSurfacePoint( sm, u + 1, v,     p10 );
				GetSurfacePoint( sm, u + 1, v + 1, p11 );
				GetSurfacePoint( sm, u,     v + 1, p01 );

				// Check if quad is planar (common for arches, pillars, pipes, curved ramps)
				Vec3dSub( du, p10, p00 );
				Vec3dSub( dv, p01, p00 );
				Vec3dCrossProduct( norm, dv, du ); // front normal = -(du x dv)
				nlen = Vec3dLen( norm );

				if ( nlen > 0.01f )
				{
					vec3d_t d11;
					fp_t plane_err;

					Vec3dScale( norm, 1.0f / nlen, norm );
					Vec3dSub( d11, p11, p00 );
					plane_err = fabs( Vec3dDotProduct( d11, norm ) );

					if ( plane_err < 0.05f )
					{
						// Verify quad convexity via consistent edge cross products
						vec3d_t e1, e2, e3, e4, c1, c2, c3, c4;
						Vec3dSub( e1, p10, p00 );
						Vec3dSub( e2, p11, p10 );
						Vec3dSub( e3, p01, p11 );
						Vec3dSub( e4, p00, p01 );
						Vec3dCrossProduct( c1, e4, e1 );
						Vec3dCrossProduct( c2, e1, e2 );
						Vec3dCrossProduct( c3, e2, e3 );
						Vec3dCrossProduct( c4, e3, e4 );
						// All corners turn in the same direction (note: e4 x e1 = -(p01-p00) x (p10-p00) = -norm)
						if ( Vec3dDotProduct( c1, norm ) < -0.01f &&
						     Vec3dDotProduct( c2, norm ) < -0.01f &&
						     Vec3dDotProduct( c3, norm ) < -0.01f &&
						     Vec3dDotProduct( c4, norm ) < -0.01f )
						{
							vec3d_t quad[4];
							Vec3dCopy( quad[0], p00 );
							Vec3dCopy( quad[1], p10 );
							Vec3dCopy( quad[2], p11 );
							Vec3dCopy( quad[3], p01 );
							if ( AddCSurfPolygonPrism( blockmap, quad, 4, norm ) )
							{
								facet_count++;
								continue;
							}
						}
					}
				}

				// Doubly-curved or non-planar cell: split into 2 beveled triangle prisms
				if ( AddCSurfTriPrism( blockmap, p00, p10, p01 ) )
					facet_count++;
				if ( AddCSurfTriPrism( blockmap, p10, p11, p01 ) )
					facet_count++;
			}
		}

		FreeSurfacePoints( sm );
		FreeBezierSurface( sc );
		csurf_count++;
	}

	if ( csurf_count > 0 )
	{
		printf( " + %d csurf collision shapes (%d facets)", csurf_count, facet_count );
	}
	return facet_count;
}

static int G_InitBlockmapCFaces( blockmap_t *blockmap, g_map_t *map )
{
	hobj_search_iterator_t	iter;
	hobj_t			*shape;
	int			cface_count = 0;
	int			facet_count = 0;

	if ( !map->shapehm || !map->planehm )
		return 0;

	InitClassSearchIterator( &iter, HManagerGetRootClass( map->shapehm ), "shape" );
	for ( ; ( shape = SearchGetNextClass( &iter ) ); )
	{
		hpair_t		*pair;
		hobj_t		*cface;
		hobj_t		*plane;
		vec3d_t		norm;
		fp_t		dist;
		int		pointnum, i, j;
		vec3d_t		pts[128 * 3];
		mesh_t		*mesh;
		vec3d_t		*m_verts;
		int		*m_vrefs;
		int		vnum = 0, vrefnum = 0;

		pair = FindHPair( shape, "tess_name" );
		if ( !pair || strcmp( pair->value, "cface" ) != 0 )
			continue;

		cface = FindClassType( shape, "cface" );
		if ( !cface )
			continue;

		EasyFindInt( &pointnum, cface, "pointnum" );
		if ( pointnum < 6 || pointnum >= 128 * 3 || ( pointnum & 1 ) )
			continue;

		plane = EasyLookupClsref( cface, "plane", map->planehm );
		EasyFindVec3d( norm, plane, "norm" );
		EasyFindFloat( &dist, plane, "dist" );

		for ( i = 0; i < pointnum; i++ )
		{
			char key[32];
			sprintf( key, "u%d_v0", i );
			EasyFindVec3d( pts[i], cface, key );
		}

		Trify_BeginGenericPolygon();
		Trify_SetPlane( norm, dist );

		for ( i = 0; i < pointnum; i += 2 )
		{
			int p1 = i;
			int p2 = i + 1;
			int p3 = ( i + 2 == pointnum ) ? 0 : ( i + 2 );

			if ( ShapeU_AreCollinearPoints( pts[p1], pts[p3], pts[p2] ) )
			{
				Trify_AddPoint( pts[p1] );
			}
			else
			{
				curve_ctrl_t *curve = NewBezierCurve( 3 );
				curve_points_t *cpts;

				SetCurveCtrlPoint( curve, 0, pts[p1] );
				SetCurveCtrlPoint( curve, 1, pts[p2] );
				SetCurveCtrlPoint( curve, 2, pts[p3] );

				cpts = EvalCurvePoints( curve, CSURF_COLLIDE_LOD );
				for ( j = 0; j < CSURF_COLLIDE_LOD - 1; j++ )
				{
					vec3d_t pos;
					GetCurvePoint( cpts, j, pos );
					Trify_AddPoint( pos );
				}
				FreeCurvePoints( cpts );
				FreeBezierCurve( curve );
			}
		}

		mesh = Trify_End();
		if ( mesh )
		{
			Mesh_GetVec3dBase( mesh, 0, &vnum, &m_verts );
			Mesh_GetIntBase( mesh, 1, &vrefnum, &m_vrefs );

			for ( i = 0; i + 2 < vrefnum; i += 3 )
			{
				vec3d_t tri[3];
				Vec3dCopy( tri[0], m_verts[m_vrefs[i]] );
				Vec3dCopy( tri[1], m_verts[m_vrefs[i + 1]] );
				Vec3dCopy( tri[2], m_verts[m_vrefs[i + 2]] );

				if ( AddCSurfPolygonPrism( blockmap, tri, 3, norm ) )
					facet_count++;
			}

			Mesh_Free( mesh );
		}
		cface_count++;
	}

	if ( cface_count > 0 )
	{
		printf( " + %d cface collision shapes (%d facets)", cface_count, facet_count );
	}
	return facet_count;
}

static int G_InitBlockmapStaticMeshes( blockmap_t *blockmap, g_map_t *map )
{
	hobj_search_iterator_t	iter;
	hobj_t			*shape;
	int			sm_count = 0;
	int			obj_count = 0;

	if ( !map->shapehm )
		return 0;

	InitClassSearchIterator( &iter, HManagerGetRootClass( map->shapehm ), "shape" );
	for ( ; ( shape = SearchGetNextClass( &iter ) ); )
	{
		hpair_t		*pair;
		const char	*col_mode = "bbox";

		pair = FindHPair( shape, "tess_name" );
		if ( !pair || strcmp( pair->value, "static_mesh" ) != 0 )
			continue;

		pair = FindHPair( shape, "collision" );
		if ( pair )
			col_mode = pair->value;

		if ( !strcmp( col_mode, "none" ) )
			continue;

		if ( !strcmp( col_mode, "tri_prism" ) && map->glmesh )
		{
			hobj_t	*glmesh = FindClassType( shape, "glmesh" );
			int	ofs_v = 0, num_v = 0, ofs_n = 0, num_n = 0, t;
			vec3d_t	*verts, *norms = NULL;

			if ( !glmesh )
				continue;
			EasyFindInt( &ofs_v, glmesh, "ofs_vertex" );
			EasyFindInt( &num_v, glmesh, "num_vertex" );
			verts = (vec3d_t *)&map->glmesh[ofs_v];
			if ( FindHPair( glmesh, "ofs_normal" ) && FindHPair( glmesh, "num_normal" ) )
			{
				EasyFindInt( &ofs_n, glmesh, "ofs_normal" );
				EasyFindInt( &num_n, glmesh, "num_normal" );
				if ( num_n == num_v )
					norms = (vec3d_t *)&map->glmesh[ofs_n];
			}

			for ( t = 0; t + 2 < num_v; t += 3 )
			{
				vec3d_t	ab, ac, fn, tri[3];
				fp_t	flen;

				Vec3dSub( ab, verts[t + 1], verts[t] );
				Vec3dSub( ac, verts[t + 2], verts[t] );
				Vec3dCrossProduct( fn, ab, ac );
				flen = Vec3dLen( fn );
				if ( flen < 0.01f )
					continue;
				Vec3dScale( fn, 1.0f / flen, fn );

				// Align front normal with stored vertex normals so prism extrudes strictly inward
				if ( norms )
				{
					vec3d_t	vn;
					vn[0] = norms[t][0] + norms[t + 1][0] + norms[t + 2][0];
					vn[1] = norms[t][1] + norms[t + 1][1] + norms[t + 2][1];
					vn[2] = norms[t][2] + norms[t + 1][2] + norms[t + 2][2];
					if ( Vec3dDotProduct( fn, vn ) < 0.0f )
						Vec3dFlip( fn, fn );
				}

				Vec3dCopy( tri[0], verts[t] );
				Vec3dCopy( tri[1], verts[t + 1] );
				Vec3dCopy( tri[2], verts[t + 2] );
				if ( AddCSurfPolygonPrism( blockmap, tri, 3, fn ) )
					obj_count++;
			}
			sm_count++;
		}
		else
		{
			// Default: "bbox" -> 6-plane AABB solid hull
			vec3d_t		bmin, bmax;
			mapobject_t	*mapobj;
			int		i;
			static const fp_t ax_norms[6][3] = {
				{  1.0f,  0.0f,  0.0f },
				{ -1.0f,  0.0f,  0.0f },
				{  0.0f,  1.0f,  0.0f },
				{  0.0f, -1.0f,  0.0f },
				{  0.0f,  0.0f,  1.0f },
				{  0.0f,  0.0f, -1.0f }
			};
			fp_t		ax_dists[6];

			if ( !FindHPair( shape, "min" ) || !FindHPair( shape, "max" ) )
				continue;
			EasyFindVec3d( bmin, shape, "min" );
			EasyFindVec3d( bmax, shape, "max" );

			ax_dists[0] =  bmax[0];
			ax_dists[1] = -bmin[0];
			ax_dists[2] =  bmax[1];
			ax_dists[3] = -bmin[1];
			ax_dists[4] =  bmax[2];
			ax_dists[5] = -bmin[2];

			mapobj = G_NewBlockmapObject( 6 );
			IVec3dRint( mapobj->min, bmin );
			IVec3dRint( mapobj->max, bmax );
			for ( i = 0; i < 3; i++ )
			{
				mapobj->min[i] -= 16;
				mapobj->max[i] += 16;
			}
			for ( i = 0; i < 6; i++ )
			{
				mapobj->planes[i].norm[0] = ax_norms[i][0];
				mapobj->planes[i].norm[1] = ax_norms[i][1];
				mapobj->planes[i].norm[2] = ax_norms[i][2];
				mapobj->planes[i].dist = ax_dists[i];
				mapobj->planes[i].surf_flags = BM_SURF_MAP_WALL;
			}
			G_BlockmapLinkObject( blockmap, mapobj );
			U_ListInsertAtHead( &blockmap->obj_list, mapobj );
			obj_count++;
			sm_count++;
		}
	}

	if ( sm_count > 0 )
	{
		printf( " + %d static_mesh collision shapes (%d hulls)", sm_count, obj_count );
	}
	return obj_count;
}

/*
  ==================================================
  Init blockmap from a game map

  ==================================================
*/

#define MAX_PLANES_PER_BLOCKMAPBRUSH		( 128 )

void G_InitBlockmap( g_map_t *map )
{
	blockmap_t		*blockmap;
	hobj_search_iterator_t	iter;
	hobj_search_iterator_t	surfiter;
	hobj_t		*brush;
	hobj_t		*surface;
	hobj_t		*plane;
	hpair_t		*pair;
// 	int		num; 
    int i;
// 	int			planenum;
	vec3d_t			norms[MAX_PLANES_PER_BLOCKMAPBRUSH];
	fp_t			dists[MAX_PLANES_PER_BLOCKMAPBRUSH];
	flag_t			flags[MAX_PLANES_PER_BLOCKMAPBRUSH];
// 	char		tt[256];

	int		mapobjectnum = 0;
	linknodenum = 0;

	printf( "G_InitBlockmap: " );

	blockmap = G_NewBlockmap();
	map->blockmap = blockmap;

	U_InitList( &blockmap->obj_list );

	InitClassSearchIterator( &iter, HManagerGetRootClass( map->blockmaphm ), "bspbrush" );
	for ( ; ( brush = SearchGetNextClass( &iter ) ); )
	{
		int		planenum;
		mapobject_t	*mapobj;
		vec3d_t		min, max;

		EasyFindVec3d( min, brush, "min" );
		EasyFindVec3d( max, brush, "max" );

		if ( max[0] < -999990.0 )
		{
			// brush has no relevant surfaces
			continue;
		}
		
		planenum = 0;
		InitClassSearchIterator( &surfiter, brush, "surface" );
		for ( ; ( surface = SearchGetNextClass( &surfiter ) );  )	
		{

			cplane_t		*pl;
			
			if ( planenum == MAX_PLANES_PER_BLOCKMAPBRUSH )
				__error( "reached MAX_PLANES_PER_BLOCKMAPBRUSH\n" );
			
			//
			// get surface plane
			//

			pair = FindHPair( surface, "plane" );
			if ( !pair )
				__error( "missing 'plane' in surface '%s'.\n", surface->name );
			plane = HManagerSearchClassName( map->planehm, pair->value );
			if ( !plane )
				__error( "surface '%s' can't find plane '%s'.\n", surface->name, pair->value );
			

			pl = (cplane_t *)GetClassExtra( plane );
			Vec3dCopy( norms[planenum], pl->norm );
			dists[planenum] = pl->dist;

			//
			// get surface flags
			//

			flags[planenum] = 0;
			if ( EasyCompareValue( surface, "surf_sky", "1" ) )
			{
				flags[planenum] |= BM_SURF_MAP_SKY;
			}
			else
			{
				flags[planenum] |= BM_SURF_MAP_WALL;
			}
			
			planenum++;
		}      

		mapobj = G_NewBlockmapObject( planenum );
		mapobjectnum++;
		IVec3dRint( mapobj->min, min );
		IVec3dRint( mapobj->max, max );	       
		
		// expand bound box, to a minimum size of 32 each axis
		// the minimum trace step is 16
		for ( i = 0; i < 3; i++ )
		{
			mapobj->min[i] -= 16;
			mapobj->max[i] += 16;
		}

//		IVec3dPrint( mapobj->min );
//		IVec3dPrint( mapobj->max );

		// fix -0.0 to 0.0
		for ( i = 0; i < planenum; i++ )
		{
			int		j;

			for ( j = 0; j < 3; j++ )
			{
				if ( norms[i][j] == -0.0 )
				{
					norms[i][j] = 0.0;
				}
			}


			Vec3dCopy( mapobj->planes[i].norm, norms[i] );
			
			mapobj->planes[i].dist = dists[i];
			mapobj->planes[i].surf_flags = flags[i];
		}
		G_BlockmapLinkObject( blockmap, mapobj );		

		U_ListInsertAtHead( &blockmap->obj_list, mapobj );
	}
	
	mapobjectnum += G_InitBlockmapCSurfs( blockmap, map );
	mapobjectnum += G_InitBlockmapCFaces( blockmap, map );
	mapobjectnum += G_InitBlockmapStaticMeshes( blockmap, map );
	printf( " %d mapblocks with %d mapobjects and %d mapobjectrefs\n", blockmap->mapblocknum, mapobjectnum, linknodenum );
	
}

/*
  ==================================================
  Clean up blockmap

  ==================================================
*/
void G_CleanUpBlockmap( blockmap_t *bm )
{
	mapobject_t	*mapobj;

	for ( ; ( mapobj = (mapobject_t *)U_ListRemoveAtHead( &bm->obj_list ) ) ; )
	{
		G_BlockmapUnlinkObject( bm, mapobj );
		G_FreeBlockmapObject( mapobj );
	}

	U_CleanUpList( &bm->obj_list, NULL );
}
