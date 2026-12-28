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



// meh_service.cpp
//
// Reader for the minima external hash (MEH) format.
// Uses only ANSI C stdio (fopen/fseek/fread/ftell). No mmap.

#include "meh_service.h"

#include <string.h>

#include "shock.h"
#include "ib_defs.h"


/*
  ====================
  MEH_Align

  Round value up to MEH_ALIGN boundary.
  ====================
*/
static long MEH_Align( long v )
{
	return v + (MEH_ALIGN - (v % MEH_ALIGN)) % MEH_ALIGN;
}


/*
  ====================
  MEH_HashString

  DJB2 variant: hash = ((hash << 5) + hash) ^ c, seed 5381.
  Must match the builder in minimal_external_hash.h.
  ====================
*/
uint64_t MEH_HashString( const char *s )
{
	uint64_t	hash;

	hash = 5381;
	while( *s != 0 )
	{
		hash = ((hash << 5) + hash) ^ (unsigned char)(*s);
		s++;
	}

	return hash;
}


/*
  ====================
  MEH_OpenContext

  Open a .meh file and read the table size from EOF.
  Returns 1 on success, 0 on failure.
  ====================
*/
int MEH_OpenContext( meh_context_t *ctx, const char *filename )
{
	__chkptr( ctx );
	__chkptr( filename );

	memset( ctx, 0, sizeof( meh_context_t ));

	ctx->fp = fopen( filename, "rb" );
	if( !ctx->fp )
	{
		return 0;
	}

	// get file size
	fseek( ctx->fp, 0, SEEK_END );
	ctx->file_size = ftell( ctx->fp );

	if( ctx->file_size <= MEH_INT_SIZE )
	{
		fclose( ctx->fp );
		ctx->fp = NULL;
		return 0;
	}

	// read table size from last 8 bytes
	fseek( ctx->fp, ctx->file_size - MEH_INT_SIZE, SEEK_SET );
	if( fread( &ctx->table_size, MEH_INT_SIZE, 1, ctx->fp ) != 1 )
	{
		fclose( ctx->fp );
		ctx->fp = NULL;
		return 0;
	}

	if( ctx->table_size <= 0 )
	{
		fclose( ctx->fp );
		ctx->fp = NULL;
		return 0;
	}

	return 1;
}


/*
  ====================
  MEH_CloseContext
  ====================
*/
void MEH_CloseContext( meh_context_t *ctx )
{
	__chkptr( ctx );

	if( ctx->fp )
	{
		fclose( ctx->fp );
		ctx->fp = NULL;
	}
}


/*
  ====================
  MEH_ReadInt

  Read an int64 at the current file position.
  ====================
*/
static int MEH_ReadInt( meh_context_t *ctx, int64_t *out )
{
	if( fread( out, MEH_INT_SIZE, 1, ctx->fp ) != 1 )
	{
		return 0;
	}
	return 1;
}


/*
  ====================
  MEH_ReadString

  Read a null-terminated string at the current file position
  into buf (max bufsize bytes including the null).
  Returns length on success, -1 on failure.
  ====================
*/
static int MEH_ReadString( meh_context_t *ctx, char *buf, int bufsize )
{
	int		i;
	int		c;

	for( i = 0; i < bufsize - 1; i++ )
	{
		c = fgetc( ctx->fp );
		if( c == EOF )
		{
			return -1;
		}
		buf[i] = (char)c;
		if( c == 0 )
		{
			return i;
		}
	}

	buf[bufsize - 1] = 0;
	return -1;
}


/*
  ====================
  MEH_Find

  Look up name in the hash chains.
  On success returns 1 and sets *out_offset to the file offset
  of the entry's data and *out_size to the data size.
  Returns 0 if not found.
  ====================
*/
int MEH_Find( meh_context_t *ctx, const char *name, long *out_offset, unsigned int *out_size )
{
	uint64_t	hash;
	int64_t		bucket;
	int64_t		offset;
	int64_t		next_offset;
	int64_t		entry_size;
	long		data_offset;
	char		entry_name[IB_MAX_PATH];
	int		name_len;

	__chkptr( ctx );
	__chkptr( ctx->fp );
	__chkptr( name );
	__chkptr( out_offset );
	__chkptr( out_size );

	hash = MEH_HashString( name );
	bucket = (int64_t)(hash % (uint64_t)ctx->table_size);

	// read start offset of hash chain from bucket
	if( fseek( ctx->fp, (long)(bucket * MEH_INT_SIZE), SEEK_SET ) != 0 )
	{
		return 0;
	}
	if( !MEH_ReadInt( ctx, &offset ) )
	{
		return 0;
	}

	// traverse hash chain
	while( offset != 0 )
	{
		if( offset < 0 || offset > ctx->file_size - MEH_INT_SIZE )
		{
			__error( "MEH: offset out of range: %lld\n", (long long)offset );
		}

		if( fseek( ctx->fp, (long)offset, SEEK_SET ) != 0 )
		{
			return 0;
		}

		// read next pointer
		if( !MEH_ReadInt( ctx, &next_offset ) )
		{
			return 0;
		}

		// read entry name
		name_len = MEH_ReadString( ctx, entry_name, sizeof( entry_name ));
		if( name_len < 0 )
		{
			return 0;
		}

		if( strcmp( entry_name, name ) == 0 )
		{
			// found: read size
			if( !MEH_ReadInt( ctx, &entry_size ) )
			{
				return 0;
			}

			// data starts at next 32-byte boundary after size field
			data_offset = MEH_Align( ftell( ctx->fp ));

			if( data_offset + entry_size > ctx->file_size )
			{
				__error( "MEH: entry '%s' data out of range\n", name );
			}

			*out_offset = data_offset;
			*out_size = (unsigned int)entry_size;
			return 1;
		}

		offset = next_offset;
	}

	// fell through: not found
	return 0;
}
