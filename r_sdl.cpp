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
 * Contributors:
 *     Matthias C. Berger (mcb77@gmx.de) - initial API and implementation
 *     Simon Berger (simberger@gmail.com) - initial API and implementation
 */

#define vgl_notextern

#include "interfaces.h"
#include "r_private.h"
#include "r_interface.h"

#include <SDL.h>

static SDL_Window *sdl_window = nullptr;
static SDL_GLContext sdl_glctx = nullptr;
static bool sdl_video_up = false;

sh_var_t *r_devicewidth, *r_deviceheight;
static sh_var_t *r_fullscreen;

static char shiftmap[256];

static const unsigned int KEVENTLIST_MAX = 128;
keyevent_t keventlist[KEVENTLIST_MAX];
unsigned int keventlistptr;
int md_x, md_y;

gl_info_t *r_glinfo = NULL;

static void I_PushEvent( unsigned int gsksym, unsigned int type )
{
	if ( gsksym == 0 ) {
		return;
	}
	if ( keventlistptr >= KEVENTLIST_MAX ) {
		return;
	}
	keventlist[keventlistptr].sym = ( gs_ksym ) gsksym;
	keventlist[keventlistptr].type = type;
	keventlistptr++;
}

static void I_SDLStartUp();
static void I_SDLDoKey( const SDL_Event &event );
static void I_SDLDoMouseMotion( const SDL_Event &event );
static void I_SDLDoMouseButton( const SDL_Event &event );
static void I_SDLDoMouseWheel( const SDL_Event &event );

static void R_UpdateDrawableSize()
{
	if ( !sdl_window ) {
		return;
	}
	int w = 0, h = 0;
	SDL_GL_GetDrawableSize( sdl_window, &w, &h );
	if ( w > 0 && h > 0 ) {
		char buf[32];
		snprintf( buf, sizeof( buf ), "%d", w );
		SHP_SetVar( "r_devicewidth", buf, 0 );
		snprintf( buf, sizeof( buf ), "%d", h );
		SHP_SetVar( "r_deviceheight", buf, 0 );
	}
}

/*
  ====================
  R_StartUp

  ====================
*/
void R_StartUp()
{
	TFUNC_ENTER;

	if ( SDL_InitSubSystem( SDL_INIT_VIDEO ) < 0 ) {
		__error( "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s\n", SDL_GetError() );
	}
	sdl_video_up = true;

	r_devicewidth = SHP_GetVar( "r_devicewidth" );
	r_deviceheight = SHP_GetVar( "r_deviceheight" );
	r_fullscreen = SHP_GetVar( "r_fullscreen" );

	SDL_GL_SetAttribute( SDL_GL_RED_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 24 );
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	SDL_GL_SetAttribute( SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY );

	Uint32 win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
	if ( r_fullscreen->ivalue ) {
		win_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	}

	int width = r_devicewidth->ivalue > 0 ? ( int ) r_devicewidth->ivalue : 1024;
	int height = r_deviceheight->ivalue > 0 ? ( int ) r_deviceheight->ivalue : 768;

	sdl_window = SDL_CreateWindow(
		"Darkest Days",
		SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED,
		width,
		height,
		win_flags );
	if ( !sdl_window ) {
		__error( "SDL_CreateWindow failed: %s\n", SDL_GetError() );
	}

	sdl_glctx = SDL_GL_CreateContext( sdl_window );
	if ( !sdl_glctx ) {
		__error( "SDL_GL_CreateContext failed: %s\n", SDL_GetError() );
	}

	if ( SDL_GL_SetSwapInterval( -1 ) < 0 ) {
		SDL_GL_SetSwapInterval( 1 );
	}

	R_UpdateDrawableSize();
	I_SDLStartUp();

	r_glinfo = NEWTYPE( gl_info_t );
	r_glinfo->arb_multitexture = 1;
	r_glinfo->texenv_units = 1;
	r_glinfo->texenv_have_add = 1;
	r_glinfo->flushinterval = 1024;

	glClearColor( 0.0f, 0.0f, 0.0f, 1.0f );
	glClear( GL_COLOR_BUFFER_BIT );
	SDL_GL_SwapWindow( sdl_window );

	R_Talk();

	if ( r_fullscreen->ivalue ) {
		R_Hint( R_HINT_GRAB_MOUSE );
	}

	TFUNC_LEAVE;
}

/*
  ====================
  R_ShutDown

  ====================
*/
void R_ShutDown()
{
	TFUNC_ENTER;

	__named_message( "\n" );

	if ( sdl_video_up ) {
		SDL_SetRelativeMouseMode( SDL_FALSE );
		if ( sdl_glctx ) {
			SDL_GL_DeleteContext( sdl_glctx );
			sdl_glctx = nullptr;
		}
		if ( sdl_window ) {
			SDL_DestroyWindow( sdl_window );
			sdl_window = nullptr;
		}
		SDL_QuitSubSystem( SDL_INIT_VIDEO );
		sdl_video_up = false;
	}

	TFUNC_LEAVE;
}

/*
  ====================
  R_SwapBuffer

  ====================
*/
void R_SwapBuffer( void )
{
	if ( sdl_window ) {
		SDL_GL_SwapWindow( sdl_window );
	}
}

void *R_GetGLProcAddress( const char *name )
{
	return SDL_GL_GetProcAddress( name );
}

void R_Hint( int hint )
{
	switch ( hint ) {
	case R_HINT_GRAB_MOUSE:
		SDL_SetRelativeMouseMode( SDL_TRUE );
		break;

	case R_HINT_UNGRAB_MOUSE:
		SDL_SetRelativeMouseMode( SDL_FALSE );
		break;

	default:
		__warning( "unknown render hint: %d\n", hint );
		break;
	}
}

void I_Update()
{
	SDL_Event event;
	keventlistptr = 1;
	md_x = md_y = 0;

	while ( SDL_PollEvent( &event ) ) {
		switch ( event.type ) {
		case SDL_QUIT:
			SHP_ParseBuf( "quit" );
			break;

		case SDL_WINDOWEVENT:
			if ( event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
			     event.window.event == SDL_WINDOWEVENT_RESIZED ) {
				R_UpdateDrawableSize();
			}
			break;

		case SDL_MOUSEMOTION:
			I_SDLDoMouseMotion( event );
			break;

		case SDL_MOUSEBUTTONUP:
		case SDL_MOUSEBUTTONDOWN:
			I_SDLDoMouseButton( event );
			break;

		case SDL_MOUSEWHEEL:
			I_SDLDoMouseWheel( event );
			break;

		case SDL_KEYDOWN:
		case SDL_KEYUP:
			I_SDLDoKey( event );
			break;

		default:
			break;
		}
	}

	keventlist[0].sym = ( gs_ksym ) keventlistptr; // first element in list is listsize!
}

static void I_SDLStartUp()
{
	for ( size_t i = 0; i < 256; i++ ) {
		shiftmap[i] = 0;
	}

	shiftmap['1'] = '!';
	shiftmap['2'] = '@';
	shiftmap['3'] = '#';
	shiftmap['4'] = '$';
	shiftmap['5'] = '%';
	shiftmap['6'] = '^';
	shiftmap['7'] = '&';
	shiftmap['8'] = '*';
	shiftmap['9'] = '(';
	shiftmap['0'] = ')';
	shiftmap['-'] = '_';
	shiftmap['='] = '+';
	shiftmap['\\'] = '|';
	shiftmap['['] = '{';
	shiftmap[']'] = '}';
	shiftmap[';'] = ':';
	shiftmap['\''] = '"';
	shiftmap[','] = '<';
	shiftmap['.'] = '>';
	shiftmap['/'] = '?';
	shiftmap['`'] = '~';
}

static void I_SDLDoKey( const SDL_Event &event )
{
	unsigned int gsksym = 0;
	unsigned int type = ( event.key.type == SDL_KEYDOWN ) ? SYMTYPE_PRESS : SYMTYPE_RELEASE;

	switch ( event.key.keysym.sym ) {
	case SDLK_BACKSPACE:
		gsksym = '\b';
		break;

	case SDLK_TAB:
		gsksym = '\t';
		break;

	case SDLK_RETURN:
	case SDLK_KP_ENTER:
		gsksym = '\n';
		break;

	case SDLK_UP:
		gsksym = GSK_CUP;
		break;

	case SDLK_DOWN:
		gsksym = GSK_CDOWN;
		break;

	case SDLK_RIGHT:
		gsksym = GSK_CRIGHT;
		break;

	case SDLK_LEFT:
		gsksym = GSK_CLEFT;
		break;

	case SDLK_RSHIFT:
	case SDLK_LSHIFT:
		gsksym = GSK_SHIFT;
		break;

	case SDLK_RCTRL:
	case SDLK_LCTRL:
		gsksym = GSK_CTRL;
		break;

	case SDLK_RALT:
	case SDLK_LALT:
		gsksym = GSK_ALT;
		break;

	case SDLK_RGUI:
	case SDLK_LGUI:
		gsksym = GSK_FUCK0;
		break;

	case SDLK_INSERT:
		gsksym = GSK_INSERT;
		break;

	case SDLK_HOME:
		gsksym = GSK_HOME;
		break;

	case SDLK_END:
		gsksym = GSK_END;
		break;

	case SDLK_PAGEUP:
		gsksym = GSK_PGUP;
		break;

	case SDLK_PAGEDOWN:
		gsksym = GSK_PGDN;
		break;

	case SDLK_ESCAPE:
		gsksym = GSK_ESCAPE;
		break;

	case SDLK_F1:
		gsksym = GSK_F1;
		break;

	case SDLK_F2:
		gsksym = GSK_F2;
		break;

	case SDLK_F3:
		gsksym = GSK_F3;
		break;

	case SDLK_F4:
		gsksym = GSK_F4;
		break;

	case SDLK_F5:
		gsksym = GSK_F5;
		break;

	case SDLK_F6:
		gsksym = GSK_F6;
		break;

	case SDLK_F7:
		gsksym = GSK_F7;
		break;

	case SDLK_F8:
		gsksym = GSK_F8;
		break;

	case SDLK_F9:
		gsksym = GSK_F9;
		break;

	case SDLK_F10:
		gsksym = GSK_F10;
		break;

	case SDLK_F11:
		gsksym = GSK_F11;
		break;

	case SDLK_F12:
		gsksym = GSK_F12;
		break;

	default:
		if ( ( event.key.keysym.sym >= 0x020 ) && ( event.key.keysym.sym <= 0x07f ) ) {
			gsksym = ( unsigned int ) event.key.keysym.sym;
		}
		break;
	}

	if ( gsksym < 256 && ( event.key.keysym.mod & KMOD_SHIFT ) ) {
		if ( shiftmap[gsksym] ) {
			gsksym = ( unsigned char ) shiftmap[gsksym];
		} else if ( gsksym >= 'a' && gsksym <= 'z' ) {
			gsksym = gsksym - 'a' + 'A';
		}
	}

	I_PushEvent( gsksym, type );
}

static void I_SDLDoMouseMotion( const SDL_Event &event )
{
	md_x += event.motion.xrel;
	md_y += event.motion.yrel;
}

static void I_SDLDoMouseButton( const SDL_Event &event )
{
	unsigned int gsksym = 0;
	unsigned int type = ( event.button.type == SDL_MOUSEBUTTONDOWN ) ? SYMTYPE_PRESS : SYMTYPE_RELEASE;

	switch ( event.button.button ) {
	case SDL_BUTTON_LEFT:
		gsksym = GSK_BUTTON1;
		break;

	case SDL_BUTTON_MIDDLE:
		gsksym = GSK_BUTTON2;
		break;

	case SDL_BUTTON_RIGHT:
		gsksym = GSK_BUTTON3;
		break;

	case SDL_BUTTON_X1:
		gsksym = GSK_BUTTON4;
		break;

	case SDL_BUTTON_X2:
		gsksym = GSK_BUTTON5;
		break;

	default:
		__warning( "unknown mousebutton pressed: %d\n", event.button.button );
		break;
	}

	I_PushEvent( gsksym, type );
}

static void I_SDLDoMouseWheel( const SDL_Event &event )
{
	if ( event.wheel.y > 0 ) {
		I_PushEvent( GSK_BUTTON4, SYMTYPE_PRESS );
		I_PushEvent( GSK_BUTTON4, SYMTYPE_RELEASE );
	} else if ( event.wheel.y < 0 ) {
		I_PushEvent( GSK_BUTTON5, SYMTYPE_PRESS );
		I_PushEvent( GSK_BUTTON5, SYMTYPE_RELEASE );
	}
}

void I_SetInputMode( int _mode )
{
	__named_message( "\n" );
}

unsigned char I_GetChar()
{
	return 'q';
}
