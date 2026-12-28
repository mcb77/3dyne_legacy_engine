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



// hud_player.c

#include "cl_state.h"
#include "cl_head.h"

#include "s_mem.h"
#include "shock.h"
#include "events.h"

#include "hud_player.h"


#define HUD_SCALE_X ( 1.0/640.0 )
#define HUD_SCALE_Y ( 1.0/480.0 )

#define HUD_NUM_X ( 32.0 )
#define HUD_NUM_Y ( 32.0 )

// hacked in for td 0.2
static sh_var_t	*cl_showfrags = NULL;

static void SetDiText( di_text_t *di, const char *string, int x, int y )
{
	di->x = x * HUD_SCALE_X;
	di->y = y * HUD_SCALE_Y;

	strncpy( di->string, string, DI_TEXT_STRINGSIZE );
}

static void SetDiRect( di_rect_t *di_arg, const char *resname, int x, int y, int w, int h )
{
	di_arg->gltex = g_api.GI_ResourceSearch( resname );
	di_arg->x = x * HUD_SCALE_X;			
	di_arg->y = y * HUD_SCALE_Y;

	di_arg->w = w * HUD_SCALE_X;	
	di_arg->h = h * HUD_SCALE_Y;
	
	di_arg->tx = 0.0;
	di_arg->ty = 0.0;
	di_arg->tw = 1.0;
	di_arg->th = 1.0;

	di_arg->flat_color[0] = 0xff;
	di_arg->flat_color[1] = 0xff;
	di_arg->flat_color[2] = 0xff;
	di_arg->flat_color[3] = 0xff;
}


/*
  ==================================================
  players main hud

  ==================================================
*/

void HUD_PlayerInit( hud_player_t *hud )
{
	//
	// init test rect
	//

	int	i;
	char	name[128];

	for( i = 0; i < 11; i++ )
	{
		
		if( i != 10 )
			sprintf( name, "gltex.hud.%d", i );
		else
			sprintf( name, "gltex.hud.minus" );
		
		hud->num[i] = g_api.GI_ResourceSearch( name );
	}

	SetDiRect( &hud->di_back, "gltex.hud.back", 254, 0, 132, 34 );
	SetDiRect( &hud->di_face, "gltex.smilie.nice", 256, 0, HUD_NUM_X, HUD_NUM_Y );
	SetDiRect( &hud->di_health[0], "gltex.hud.0", 288, 0, HUD_NUM_X, HUD_NUM_Y );
	SetDiRect( &hud->di_health[1], "gltex.hud.1", 320, 0, HUD_NUM_X, HUD_NUM_Y );
	SetDiRect( &hud->di_health[2], "gltex.hud.2", 352, 0, HUD_NUM_X, HUD_NUM_Y );
	SetDiRect( &hud->di_crosshair, "gltex.hud.crosshair01", 304, 224, HUD_NUM_X, HUD_NUM_Y );

	// Keycard HUD badges (bottom-left above ammo; colored Red, Blue, Yellow)
	SetDiRect( &hud->di_key_badge[0], "gltex.hud.back", 8, 58, 22, 16 );
	hud->di_key_badge[0].flat_color[0] = 255;
	hud->di_key_badge[0].flat_color[1] = 45;
	hud->di_key_badge[0].flat_color[2] = 45;
	hud->di_key_badge[0].flat_color[3] = 255;

	SetDiRect( &hud->di_key_badge[1], "gltex.hud.back", 34, 58, 22, 16 );
	hud->di_key_badge[1].flat_color[0] = 55;
	hud->di_key_badge[1].flat_color[1] = 145;
	hud->di_key_badge[1].flat_color[2] = 255;
	hud->di_key_badge[1].flat_color[3] = 255;

	SetDiRect( &hud->di_key_badge[2], "gltex.hud.back", 60, 58, 22, 16 );
	hud->di_key_badge[2].flat_color[0] = 255;
	hud->di_key_badge[2].flat_color[1] = 220;
	hud->di_key_badge[2].flat_color[2] = 45;
	hud->di_key_badge[2].flat_color[3] = 255;

// test text (LA_DrawString uses bottom-up Y: 0=bottom, 480=top)
	SetDiText( &hud->di_frag, "frags: 0", 0, 0 );
	SetDiText( &hud->di_armor, "armor: 0", 0, 18 );
	SetDiText( &hud->di_ammo, "rkt: 20  shl: 24", 0, 36 );
	SetDiText( &hud->di_quad, "", 190, 444 );
	SetDiText( &hud->di_keys, "", 90, 58 );
	SetDiText( &hud->di_pickup, "", 210, 418 );

	hud->health = 100;
	hud->armor = 0;
	hud->quad_sec = 0;
	hud->keys = 0;
	hud->ammo_rockets = 20;
	hud->ammo_shells = 24;
	hud->last_pickup_style = itemStyle_none;
	hud->pickup_seq = 0;
	hud->time_pickup = 0;
	
	cl_showfrags = g_api.SH_GetVar( "cl_showfrags" );


}

void HUD_PlayerCleanUp( hud_player_t *hud )
{

}


static void HUD_DrawNumHealth( hud_player_t *hud, int value )
{
	char	num[16];
	int	i;
	

	if( value > 999 )
		value = 999;

	if( value < -99 )
		value = -99;


	sprintf( num, "%i", value );

	for( i = 0; i < 3; i++ )
	{
		if( num[i] == 0 )
			break;

		if( num[i] == '-' )
			hud->di_health[i].gltex = hud->num[10];
		else
			hud->di_health[i].gltex = hud->num[num[i] - '0']; // pew!
		
		g_api.Draw_Rect( &hud->di_health[i] );
	}
	g_api.Draw_Rect( &hud->di_face );
}

static const char * HUD_PickupMessage( int style )
{
	switch ( style )
	{
	case itemStyle_health:     return "+25 HEALTH";
	case itemStyle_megahealth: return "MEGAHEALTH +100!";
	case itemStyle_armor:      return "+100 COMBAT ARMOR";
	case itemStyle_quad:       return "QUAD DAMAGE!";
	case itemStyle_rocket:     return "+8 ROCKETS";
	case itemStyle_rlaunch:    return "ROCKET LAUNCHER +10";
	case itemStyle_shells:     return "+12 SHELLS";
	case itemStyle_shotgun:    return "SHOTGUN +16";
	case itemStyle_chainsaw:   return "GUCCI CHAINSAW!";
	case itemStyle_key_red:        return "RED KEYCARD";
	case itemStyle_key_blue:       return "BLUE KEYCARD";
	case itemStyle_key_yellow:     return "YELLOW KEYCARD";
	case hudMsg_need_key_red:      return "REQUIRES RED KEYCARD!";
	case hudMsg_need_key_blue:     return "REQUIRES BLUE KEYCARD!";
	case hudMsg_need_key_yellow:   return "REQUIRES YELLOW KEYCARD!";
	case hudMsg_door_unlocked:     return "DOOR UNLOCKED!";
	case hudMsg_door_need_switch:  return "OPENED BY SWITCH!";
	default:                       return NULL;
	}
}

void HUD_PlayerDraw( hud_player_t *hud )
{
	// Full-screen translucent liquid/hazard tint behind HUD elements
	if ( hud->hazard_flags & ( playerMove_lava | playerMove_slime | playerMove_water ) )
	{
		fp_t pulse = 0.85f + 0.15f * sinf( (fp_t)cl_time * 0.012f );

		hud->di_tint.gltex = NULL;
		hud->di_tint.x = 0.0f;
		hud->di_tint.y = 0.0f;
		hud->di_tint.w = 1.0f;
		hud->di_tint.h = 1.0f;

		if ( hud->hazard_flags & playerMove_lava )
		{
			hud->di_tint.flat_color[0] = 255;
			hud->di_tint.flat_color[1] = 65;
			hud->di_tint.flat_color[2] = 10;
			hud->di_tint.flat_color[3] = (unsigned char)( 92.0f * pulse );
		}
		else if ( hud->hazard_flags & playerMove_slime )
		{
			hud->di_tint.flat_color[0] = 35;
			hud->di_tint.flat_color[1] = 215;
			hud->di_tint.flat_color[2] = 45;
			hud->di_tint.flat_color[3] = (unsigned char)( 76.0f * pulse );
		}
		else
		{
			hud->di_tint.flat_color[0] = 30;
			hud->di_tint.flat_color[1] = 110;
			hud->di_tint.flat_color[2] = 220;
			hud->di_tint.flat_color[3] = 48;
		}
		g_api.Draw_Rect( &hud->di_tint );
	}

	g_api.Draw_Rect( &hud->di_back );
	HUD_DrawNumHealth( hud, hud->health );
	g_api.Draw_Rect( &hud->di_crosshair );

	sprintf( hud->di_frag.string, "frags: %d", hud->numfrag );
	g_api.Draw_Text( &hud->di_frag );

	sprintf( hud->di_armor.string, "armor: %d", hud->armor );
	g_api.Draw_Text( &hud->di_armor );

	sprintf( hud->di_ammo.string, "rkt: %d  shl: %d", hud->ammo_rockets, hud->ammo_shells );
	g_api.Draw_Text( &hud->di_ammo );

	{
		char name[128];
		sprintf( name, "I am: %s", hud->nickname );

		SetDiText( &hud->di_nickname, name, 384, 0 );
		g_api.Draw_Text( &hud->di_nickname );
	}

	// Quad Damage active countdown banner
	if ( hud->quad_sec > 0 )
	{
		sprintf( hud->di_quad.string, "*** QUAD DAMAGE: %ds ***", hud->quad_sec );
		g_api.Draw_Text( &hud->di_quad );
	}

	// Keycard badges + label (bottom-left)
	if ( hud->keys )
	{
		char kbuf[64];
		strcpy( kbuf, "KEYS:" );
		if ( hud->keys & playerKey_red )
		{
			g_api.Draw_Rect( &hud->di_key_badge[0] );
			strcat( kbuf, " [RED]" );
		}
		if ( hud->keys & playerKey_blue )
		{
			g_api.Draw_Rect( &hud->di_key_badge[1] );
			strcat( kbuf, " [BLU]" );
		}
		if ( hud->keys & playerKey_yellow )
		{
			g_api.Draw_Rect( &hud->di_key_badge[2] );
			strcat( kbuf, " [YEL]" );
		}
		SetDiText( &hud->di_keys, kbuf, 90, 58 );
		g_api.Draw_Text( &hud->di_keys );
	}

	// Temporary pickup toast banner (2.5 seconds, upper-center)
	if ( hud->last_pickup_style != itemStyle_none &&
	     hud->time_pickup > 0 &&
	     cl_time >= hud->time_pickup &&
	     cl_time - hud->time_pickup < 2500 )
	{
		const char *msg = HUD_PickupMessage( hud->last_pickup_style );
		if ( msg )
		{
			SetDiText( &hud->di_pickup, msg, 210, 418 );
			g_api.Draw_Text( &hud->di_pickup );
		}
	}
}

/*
  ==================================================
  frag ranking hud

  ==================================================
*/

/*
  ==============================
  HUD_DrawFragRanking

  ==============================
*/

void HUD_DrawFragRanking( void )
{
	int		i, j;

	static di_text_t	frags[CL_MAX_HUD];

	if( cl_showfrags )
	{
		if( !cl_showfrags->ivalue )
			return;
	} else
		return;

	//
	// sort cl_huds by fragnum
	//
	for ( i = cl_num_hud-1; i >= 0; i-- )
	{
		for ( j = 1; j <= i; j++ )
		{
			if ( cl_huds[j-1]->numfrag > cl_huds[j]->numfrag )
			{
				hud_player_t	*tmp;
				
				tmp = cl_huds[j-1];
				cl_huds[j-1] = cl_huds[j];
				cl_huds[j] = tmp;
			}
		}
	}

	for ( i = 0; i < cl_num_hud; i++ )
	{
		char	str[256];
		sprintf( str, "rank %d: '%s' got %d frags", cl_num_hud-i, cl_huds[i]->nickname, cl_huds[i]->numfrag );
		SetDiText( &frags[i], str, 0, 256+i*20 );
		g_api.Draw_Text( &frags[i] );
	}
}
