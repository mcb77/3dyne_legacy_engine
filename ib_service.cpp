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



// ib_service.cpp

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "shock.h"
#include "ca_service.h"
#include "ib_service.h"
#include "meh_service.h"


/*
  ============================================================================

					Input Base service

  ============================================================================
*/

typedef struct {
	int			type;
	char			name[IB_MAX_PATH];
	meh_context_t		meh_ctx;
} ib_source_t;

static ib_source_t	g_sources[IB_MAX_SOURCES];
static int		g_num_sources = 0;
static int		g_started = 0;
static FILE		*g_log = NULL;
static char		g_lastname[IB_MAX_PATH];

int	ib_lastaction = 0;
int	 sc_readbytes = 0;

extern int gc_renderframe;


/*
  ============================================================================

					Disk backend

  ============================================================================
*/

static unsigned int ib_disk_GetSize( ib_file_t *self )
{
	long	pos;
	long			size;

	pos = ftell( self->priv.disk.h );
	fseek( self->priv.disk.h, 0, SEEK_END );
	size = ftell( self->priv.disk.h );
	fseek( self->priv.disk.h, pos, SEEK_SET );

	return (unsigned int)size;
}

static unsigned int ib_disk_GetPos( ib_file_t *self )
{
	return (unsigned int)ftell( self->priv.disk.h );
}

static void ib_disk_SetPos( ib_file_t *self, unsigned int pos )
{
	fseek( self->priv.disk.h, (long)pos, SEEK_SET );
}

static unsigned int ib_disk_Read( void *buf, unsigned int size, unsigned int blocks, ib_file_t *self )
{
	if( blocks != 1 )
	{
		__error( "nb != 1 not supported\n" );
	}

	return (unsigned int)fread( buf, 1, size, self->priv.disk.h );
}

static int ib_disk_GetChar( ib_file_t *self )
{
	return fgetc( self->priv.disk.h );
}

static short ib_disk_GetShort( ib_file_t *self )
{
	short		s;
	char		*x;

	x = (char *)&s;
	x[0] = (char)ib_disk_GetChar( self );
	x[1] = (char)ib_disk_GetChar( self );

	return s;
}

static int ib_disk_GetInt( ib_file_t *self )
{
	int		i;
	char		*x;

	x = (char *)&i;
	x[0] = (char)ib_disk_GetChar( self );
	x[1] = (char)ib_disk_GetChar( self );
	x[2] = (char)ib_disk_GetChar( self );
	x[3] = (char)ib_disk_GetChar( self );

	return i;
}

static void ib_disk_Close( ib_file_t *self )
{
	if( self->priv.disk.h )
	{
		fclose( self->priv.disk.h );
		self->priv.disk.h = NULL;
	}
}


/*
  ============================================================================

					MEH backend

  ============================================================================
*/

static unsigned int ib_meh_GetSize( ib_file_t *self )
{
	return self->priv.meh.size;
}

static unsigned int ib_meh_GetPos( ib_file_t *self )
{
	return (unsigned int)(ftell( self->priv.meh.h ) - self->priv.meh.base_offset);
}

static void ib_meh_SetPos( ib_file_t *self, unsigned int pos )
{
	fseek( self->priv.meh.h, self->priv.meh.base_offset + (long)pos, SEEK_SET );
}

static unsigned int ib_meh_Read( void *buf, unsigned int size, unsigned int blocks, ib_file_t *self )
{
	unsigned int	left;
	unsigned int	to_read;

	if( blocks != 1 )
	{
		__error( "nb != 1 not supported\n" );
	}

	left = self->priv.meh.size - ib_meh_GetPos( self );
	to_read = (size < left) ? size : left;

	return (unsigned int)fread( buf, 1, to_read, self->priv.meh.h );
}

static int ib_meh_GetChar( ib_file_t *self )
{
	if( ib_meh_GetPos( self ) >= self->priv.meh.size )
	{
		return -1;
	}

	return fgetc( self->priv.meh.h );
}

static short ib_meh_GetShort( ib_file_t *self )
{
	short		s;
	char		*x;

	x = (char *)&s;
	x[0] = (char)ib_meh_GetChar( self );
	x[1] = (char)ib_meh_GetChar( self );

	return s;
}

static int ib_meh_GetInt( ib_file_t *self )
{
	int		i;
	char		*x;

	x = (char *)&i;
	x[0] = (char)ib_meh_GetChar( self );
	x[1] = (char)ib_meh_GetChar( self );
	x[2] = (char)ib_meh_GetChar( self );
	x[3] = (char)ib_meh_GetChar( self );

	return i;
}

static void ib_meh_Close( ib_file_t *self )
{
	if( self->priv.meh.h )
	{
		fclose( self->priv.meh.h );
		self->priv.meh.h = NULL;
	}
}


/*
  ============================================================================

					Helpers

  ============================================================================
*/

static void ib_init_file( ib_file_t *f, int source_type, const char *filename )
{
	memset( f, 0, sizeof( ib_file_t ));

	f->source_type = source_type;
	strncpy( f->filename, filename, IB_MAX_PATH - 1 );
	f->filename[IB_MAX_PATH - 1] = 0;

	if( source_type == SOURCE_MEH )
	{
		f->GetSize	= ib_meh_GetSize;
		f->GetPos	= ib_meh_GetPos;
		f->SetPos	= ib_meh_SetPos;
		f->Read		= ib_meh_Read;
		f->GetChar	= ib_meh_GetChar;
		f->GetShort	= ib_meh_GetShort;
		f->GetInt	= ib_meh_GetInt;
		f->Close	= ib_meh_Close;
	}
	else
	{
		f->GetSize	= ib_disk_GetSize;
		f->GetPos	= ib_disk_GetPos;
		f->SetPos	= ib_disk_SetPos;
		f->Read		= ib_disk_Read;
		f->GetChar	= ib_disk_GetChar;
		f->GetShort	= ib_disk_GetShort;
		f->GetInt	= ib_disk_GetInt;
		f->Close	= ib_disk_Close;
	}
}


static int ib_path_is_file( const char *path )
{
	struct stat	st;

	if( stat( path, &st ) != 0 )
	{
		return 0;
	}

	return S_ISREG( st.st_mode );
}


static int ib_path_is_dir( const char *path )
{
	struct stat	st;

	if( stat( path, &st ) != 0 )
	{
		return 0;
	}

	return S_ISDIR( st.st_mode );
}


/*
  ====================
  IB_StartUp
  ====================
*/
void IB_StartUp( void )
{
	if( g_started )
	{
		__error( "g_started != 0\n" );
	}

	g_num_sources = 0;
	g_lastname[0] = 0;

	g_log = fopen( "ib_log.txt", "w" );

	g_started = 1;
}


/*
  ====================
  IB_ShutDown
  ====================
*/
void IB_ShutDown( void )
{
	int		i;

	if( !g_started )
	{
		__warning( "trying to shutdown IB without startup.\n" );
	}

	for( i = 0; i < g_num_sources; i++ )
	{
		if( g_sources[i].type == SOURCE_MEH )
		{
			MEH_CloseContext( &g_sources[i].meh_ctx );
		}
	}

	g_num_sources = 0;

	if( g_log )
	{
		fclose( g_log );
		g_log = NULL;
	}

	g_started = 0;
}


/*
  ====================
  IB_AddSource
  ====================
*/
void IB_AddSource( const char *name, int stype )
{
	ib_source_t	*src;

	if( !g_started )
	{
		__error( "g_started == 0\n" );
	}

	if( g_num_sources >= IB_MAX_SOURCES )
	{
		__error( "too many sources (max %d)\n", IB_MAX_SOURCES );
	}

	__named_message( "add source: %s\n", name );

	src = &g_sources[g_num_sources];
	memset( src, 0, sizeof( ib_source_t ));

	src->type = stype;
	strncpy( src->name, name, IB_MAX_PATH - 1 );
	src->name[IB_MAX_PATH - 1] = 0;

	switch( stype )
	{
		case SOURCE_DISK:
			break;

		case SOURCE_MEH:
			if( !MEH_OpenContext( &src->meh_ctx, name ))
			{
				__error( "can't open meh source: %s\n", name );
			}
			break;

		default:
			__error( "type not implemented: %d\n", stype );
			break;
	}

	if( g_log )
	{
		fprintf( g_log, "add source %d type %d name %s\n", g_num_sources, stype, name );
	}

	g_num_sources++;
}


/*
  ====================
  IB_AddArchiveSources

  Scan dir for archXX.meh / archXX.dir (XX = 00-99) and mount them
  in increasing order. Since IB_Open searches sources in reverse,
  higher numbered archives override lower ones.
  For each index, archXX.meh takes precedence over archXX.dir.
  ====================
*/
void IB_AddArchiveSources( const char *dir )
{
	int		i;
	char		path[IB_MAX_PATH];
	char		name[32];

	if( !g_started )
	{
		__error( "g_started == 0\n" );
	}

	for( i = 0; i < 100; i++ )
	{
		// archXX.meh takes precedence over archXX.dir
		snprintf( name, sizeof( name ), "arch%02d.meh", i );
		snprintf( path, sizeof( path ), "%s/%s", dir, name );
		if( ib_path_is_file( path ))
		{
			IB_AddSource( path, SOURCE_MEH );
			continue;
		}

		snprintf( name, sizeof( name ), "arch%02d.dir", i );
		snprintf( path, sizeof( path ), "%s/%s", dir, name );
		if( ib_path_is_dir( path ))
		{
			IB_AddSource( path, SOURCE_DISK );
		}
	}
}


/*
  ====================
  IB_Open

  Iterate sources in reverse order (last added has highest priority).
  ====================
*/
ib_file_t *IB_Open( const char *name )
{
	int		i;
	ib_source_t	*src;
	ib_file_t	*f;
	char		path[IB_MAX_PATH * 2];
	long		data_offset;
	unsigned int	data_size;
	FILE		*fp;

	if( !g_started )
	{
		__error( "g_started == 0\n" );
	}

	// strip leading '/'
	if( name[0] == '/' && name[1] != 0 )
	{
		__warning( "remove trailing / in %s\n", name );
		name++;
	}

	for( i = g_num_sources - 1; i >= 0; i-- )
	{
		src = &g_sources[i];

		if( src->type == SOURCE_DISK )
		{
			snprintf( path, sizeof( path ), "%s/%s", src->name, name );

			fp = fopen( path, "rb" );
			if( !fp )
			{
				continue;
			}

			f = (ib_file_t *)MM_Malloc( sizeof( ib_file_t ));
			ib_init_file( f, SOURCE_DISK, name );
			f->priv.disk.h = fp;

			if( g_log )
			{
				fprintf( g_log, "open from %d %s\n", i, name );
			}

			strncpy( g_lastname, name, IB_MAX_PATH - 1 );
			g_lastname[IB_MAX_PATH - 1] = 0;

			ib_lastaction = gc_renderframe;
			return f;
		}
		else if( src->type == SOURCE_MEH )
		{
			if( !MEH_Find( &src->meh_ctx, name, &data_offset, &data_size ))
			{
				continue;
			}

			// open a new FILE* on the same .meh file, seek to data
			fp = fopen( src->name, "rb" );
			if( !fp )
			{
				continue;
			}

			fseek( fp, data_offset, SEEK_SET );

			f = (ib_file_t *)MM_Malloc( sizeof( ib_file_t ));
			ib_init_file( f, SOURCE_MEH, name );
			f->priv.meh.h = fp;
			f->priv.meh.base_offset = data_offset;
			f->priv.meh.size = data_size;

			if( g_log )
			{
				fprintf( g_log, "open from %d %s\n", i, name );
			}

			strncpy( g_lastname, name, IB_MAX_PATH - 1 );
			g_lastname[IB_MAX_PATH - 1] = 0;

			ib_lastaction = gc_renderframe;
			return f;
		}
	}

	return NULL;
}


/*
  ====================
  IB_OpenDiskFile

  Open a raw disk file, bypassing the source list.
  ====================
*/
ib_file_t *IB_OpenDiskFile( const char *name )
{
	FILE		*fp;
	ib_file_t	*f;

	fp = fopen( name, "rb" );
	if( !fp )
	{
		return NULL;
	}

	f = (ib_file_t *)MM_Malloc( sizeof( ib_file_t ));
	ib_init_file( f, SOURCE_DISK, name );
	f->priv.disk.h = fp;

	return f;
}


/*
  ====================
  IB_DumpLastSar
  ====================
*/
void IB_DumpLastSar( const char *outdir )
{
	__warning( "out of order. doing nothing.\n" );
}


/*
  ====================
  IB_Close
  ====================
*/
void IB_Close( ib_file_t *file )
{
	__chkptr( file );

	file->Close( file );
	MM_Free( file );
}


/*
  ====================
  IB_SetPos
  ====================
*/
void IB_SetPos( ib_file_t *file, unsigned int pos )
{
	__chkptr( file );
	file->SetPos( file, pos );
}


/*
  ====================
  IB_GetPos
  ====================
*/
unsigned int IB_GetPos( ib_file_t *file )
{
	__chkptr( file );
	return file->GetPos( file );
}


/*
  ====================
  IB_GetSize
  ====================
*/
unsigned int IB_GetSize( ib_file_t *file )
{
	__chkptr( file );
	return file->GetSize( file );
}


/*
  ====================
  IB_Read
  ====================
*/
unsigned int IB_Read( void *buf, unsigned int size, unsigned int blocks, ib_file_t *file )
{
	__chkptr( file );

	sc_readbytes += size;
	return file->Read( buf, size, blocks, file );
}


/*
  ====================
  IB_GetChar
  ====================
*/
int IB_GetChar( ib_file_t *file )
{
	__chkptr( file );
	return file->GetChar( file );
}


/*
  ====================
  IB_GetShort
  ====================
*/
short IB_GetShort( ib_file_t *file )
{
	__chkptr( file );
	return file->GetShort( file );
}


/*
  ====================
  IB_GetInt
  ====================
*/
int IB_GetInt( ib_file_t *file )
{
	__chkptr( file );
	return file->GetInt( file );
}


/*
  ====================
  IB_Skip
  ====================
*/
void IB_Skip( ib_file_t *file, int size )
{
	int		i;

	for( i = 0; i < size; i++ )
	{
		IB_GetChar( file );
	}
}


/*
  ====================
  IB_ProbeSource
  ====================
*/
int IB_ProbeSource( char *name )
{
	// test for extension
	if( !memcmp( name + (strlen( name ) - 4), ".meh", 4 ))
	{
		// is meh
		return SOURCE_MEH;
	}

	// is a directory
	return SOURCE_DISK;
}


/*
  ====================
  IB_GetLastname
  ====================
*/
char *IB_GetLastname( void )
{
	if( !g_started )
	{
		__error( "g_started == 0\n" );
	}

	return g_lastname;
}
