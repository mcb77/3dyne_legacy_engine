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

// sst_sdl.cpp - SDL2 audio driver

#include <SDL.h>
#include <cstring>
#include "interfaces.h"
#include "snd_intern.h"

#define SST_PAINTBUFSIZE ( 4096 )

static sst_spec_t *myspec = nullptr;
static SDL_AudioDeviceID audio_dev = 0;
static int oldframes = 0;
static int sdl_paused = 1;
static int isup = 0;

static void SDLCALL FillAudio( void *udata, Uint8 *stream, int size )
{
	samplepair_t paintbuf[SST_PAINTBUFSIZE];
	int frames = size / 4;

	( void ) udata;

	if ( frames <= 0 || frames >= SST_PAINTBUFSIZE || !myspec ) {
		if ( frames >= SST_PAINTBUFSIZE ) {
			__warning( "too much audio data requested: %d frames\n", frames );
		}
		std::memset( stream, 0, size );
		return;
	}

	for ( int i = 0; i < frames; i++ ) {
		paintbuf[i].left = 0;
		paintbuf[i].right = 0;
	}

	SND_PaintStereo16( paintbuf, myspec, frames, oldframes );
	oldframes = frames;

	MUS_PaintStereo16( paintbuf, frames );

	int pos = 0;
	for ( int i = 0; i < frames; i++ ) {
		int left = paintbuf[i].left;
		int right = paintbuf[i].right;

		if ( left > 32767 )
			left = 32767;
		else if ( left < -32768 )
			left = -32768;

		if ( right > 32767 )
			right = 32767;
		else if ( right < -32768 )
			right = -32768;

		*( ( short * )( &stream[pos] ) ) = ( short ) left;
		*( ( short * )( &stream[pos + 2] ) ) = ( short ) right;

		pos += 4;
	}
}

int SST_StartUp( sst_spec_t *spec )
{
	SDL_AudioSpec desired, obtained;

	isup = 0;
	audio_dev = 0;
	oldframes = 0;
	__named_message( "\tSDL2 audio driver starting up ...\n" );

	if ( SDL_InitSubSystem( SDL_INIT_AUDIO ) < 0 ) {
		__warning( "Couldn't initialize SDL2 audio: %s\n", SDL_GetError() );
		return 1;
	}

	if ( !spec || !spec->ch || !spec->chnum ) {
		__warning( "invalid sst_spec_t\n" );
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		return 1;
	}

	SDL_zero( desired );
	desired.freq = 22050;
	desired.format = AUDIO_S16LSB;
	desired.channels = 2;
	desired.samples = 256;
	desired.callback = FillAudio;
	desired.userdata = nullptr;

	myspec = spec;

	// allowed_changes = 0 lets SDL2 transparently convert to the host device's native format/rate
	audio_dev = SDL_OpenAudioDevice( nullptr, 0, &desired, &obtained, 0 );
	if ( audio_dev == 0 ) {
		__warning( "SDL_OpenAudioDevice failed: '%s'\n", SDL_GetError() );
		myspec = nullptr;
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		return 1;
	}

	sdl_paused = 1;
	isup = 1;

	__named_message( "\tSDL2 audio opened: %d Hz, %d ch, %d samples\n",
		obtained.freq, obtained.channels, obtained.samples );

	return 0;
}

void SST_ShutDown()
{
	if ( !isup ) {
		return;
	}

	if ( audio_dev != 0 ) {
		SDL_CloseAudioDevice( audio_dev );
		audio_dev = 0;
	}
	myspec = nullptr;
	isup = 0;
	SDL_QuitSubSystem( SDL_INIT_AUDIO );
}

void SST_Update( fp_t ftime )
{
	( void ) ftime;
	if ( isup && sdl_paused && audio_dev != 0 ) {
		SDL_PauseAudioDevice( audio_dev, 0 );
		sdl_paused = 0;
	}
}

void SST_Lock( void )
{
	if ( isup && audio_dev != 0 ) {
		SDL_LockAudioDevice( audio_dev );
	}
}

void SST_Unlock( void )
{
	if ( isup && audio_dev != 0 ) {
		SDL_UnlockAudioDevice( audio_dev );
	}
}
