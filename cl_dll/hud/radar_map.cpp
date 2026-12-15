/*
radar_map.cpp - the map under the radar's dots (cl_radar_map, off by default)
Copyright (C) 2026

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 2 of the License, or (at
your option) any later version.

The map turns with you like the dots do and is cut to the round radar.
  cl_radar_map 0  off (the original radar)
  cl_radar_map 1  the map's overview picture (overviews/<map>.txt, the spectator map); maps that
                  have none: the places you can walk, found while you play (below)
  cl_radar_map 2  always the places you can walk
"Places you can walk" (no picture needed, any custom map): from where you and your teammates
stand, the client walks the map's solid world in 32 unit steps with the crouched player's box
(steps and jumps up to 56 units, any drop) and paints every spot it reaches. Only the world
itself: no doors, no players, nothing the server doesn't already send. The floor at your own
height is bright, other floors dim.
*/

#include "hud.h"
#include "cl_util.h"
#include "draw_util.h"
#include "triangleapi.h"
#include "event_api.h"
#include "pm_defs.h"
#include "com_model.h"
#include <math.h>
#include <string.h>
#include <vector>
#include <stdio.h>
#include <chrono>
#ifdef _WIN32
#include <direct.h>
#define MKDIR( d ) _mkdir( d )
#else
#include <sys/stat.h>
#define MKDIR( d ) mkdir( d, 0755 )
#endif

#define GRID		256		// cells on a side
#define CELL		32.0f	// world units per cell
#define HALF_WORLD	( GRID * CELL / 2.0f )
#define LAYERS		4		// floors above each other in one cell
#define NO_FLOOR	-32768
#define WALK_MS_PER_FRAME	3.0	// time to map the level each frame (it used to be 240 traces: seconds for a map)
#define CLIP_SIDES	36

static short s_floor[GRID][GRID][LAYERS];	// origin z of the crouched player standing there
struct walk_node_t { unsigned char x, y, layer; };
static std::vector<walk_node_t> s_queue;
static size_t s_queueHead;
static char s_walkMap[64];
static int s_savedCells;
static const std::chrono::steady_clock::time_point *s_deadline; // Walk_Frame's time limit // cells in the saved file (or 0): saved again only when it grew
static int s_cells;
static int s_texture;
static int s_texCells = -1;
static float s_texZ = 99999.0f, s_texTime;
static byte s_pixels[GRID * GRID * 4];

// the finished map is kept in <game>/radar/<map>.walk: the next time on that map the radar is whole at
// once. The level's plane / leaf / vertex counts say whether it is still the same version of the map
static bool Walk_FileName( char *out, size_t size )
{
	const char *game = gEngfuncs.pfnGetGameDirectory();
	char base[64];
	const char *slash = strrchr( s_walkMap, '/' );
	strlcpy( base, slash ? slash + 1 : s_walkMap, sizeof( base ));
	char *dot = strrchr( base, '.' );
	if( dot ) *dot = 0;
	if( !game || !game[0] || !base[0] || strpbrk( base, "\\:" ))
		return false;
	snprintf( out, size, "%s/radar/%s.walk", game, base );
	return true;
}

static void Walk_Key( int key[5] )
{
	cl_entity_t *world = gEngfuncs.GetEntityByIndex( 0 );
	model_t *m = world ? world->model : NULL;
	key[0] = 0x31574d52; // "RMW1"
	key[1] = GRID * 100 + LAYERS;
	key[2] = m ? m->numplanes : 0;
	key[3] = m ? m->numleafs : 0;
	key[4] = m ? m->numvertexes : 0;
}

static void Walk_Load( void )
{
	char path[256];
	int key[5], fileKey[5];
	if( !Walk_FileName( path, sizeof( path )))
		return;
	Walk_Key( key );
	if( !key[2] )
		return;
	FILE *f = fopen( path, "rb" );
	if( !f )
		return;
	if( fread( fileKey, sizeof( fileKey ), 1, f ) == 1 && !memcmp( key, fileKey, sizeof( key ))
		&& fread( s_floor, sizeof( s_floor ), 1, f ) == 1 )
	{
		s_cells = 0;
		for( int x = 0; x < GRID; x++ )
			for( int y = 0; y < GRID; y++ )
				for( int l = 0; l < LAYERS && s_floor[x][y][l] != NO_FLOOR; l++ )
					s_cells++;
		s_savedCells = s_cells;
	}
	else
	{
		// another version of the map (or a broken file): mapped again
		for( int x = 0; x < GRID; x++ )
			for( int y = 0; y < GRID; y++ )
				for( int l = 0; l < LAYERS; l++ )
					s_floor[x][y][l] = NO_FLOOR;
		s_cells = 0;
	}
	fclose( f );
}

static void Walk_Save( void )
{
	char path[256], dir[256];
	int key[5];
	if( !Walk_FileName( path, sizeof( path )))
		return;
	Walk_Key( key );
	if( !key[2] )
		return;
	snprintf( dir, sizeof( dir ), "%s/radar", gEngfuncs.pfnGetGameDirectory( ));
	MKDIR( dir );
	FILE *f = fopen( path, "wb" );
	if( !f )
		return;
	bool ok = fwrite( key, sizeof( key ), 1, f ) == 1 && fwrite( s_floor, sizeof( s_floor ), 1, f ) == 1;
	fclose( f );
	if( ok )
	{
		gEngfuncs.Con_DPrintf( "radar map: %s mapped (%d places), kept in %s\n", s_walkMap, s_cells, path );
		s_savedCells = s_cells;
	}
	else remove( path );
}

static void Walk_Reset( const char *map )
{
	for( int x = 0; x < GRID; x++ )
		for( int y = 0; y < GRID; y++ )
			for( int l = 0; l < LAYERS; l++ )
				s_floor[x][y][l] = NO_FLOOR;
	s_queue.clear();
	s_queueHead = 0;
	s_cells = 0;
	s_texCells = -1;
	s_texZ = 99999.0f;
	strlcpy( s_walkMap, map, sizeof( s_walkMap ));
	s_savedCells = 0;
	Walk_Load();
}

static inline float CellCenter( int c ) { return c * CELL - HALF_WORLD + CELL / 2; }
static inline int CellOf( float v ) { return (int)floorf(( v + HALF_WORLD ) / CELL ); }

// the floor of this cell near z: its layer, a new one, or -1 (known already / no room)
static int Walk_Add( int cx, int cy, float z )
{
	if( cx < 0 || cy < 0 || cx >= GRID || cy >= GRID || z < -32000 || z > 32000 )
		return -1;
	for( int l = 0; l < LAYERS; l++ )
	{
		if( s_floor[cx][cy][l] == NO_FLOOR )
		{
			s_floor[cx][cy][l] = (short)z;
			s_cells++;
			walk_node_t n = { (unsigned char)cx, (unsigned char)cy, (unsigned char)l };
			s_queue.push_back( n );
			return l;
		}
		if( fabsf( s_floor[cx][cy][l] - z ) < 48.0f )
			return -1;
	}
	return -1;
}

static void Walk_Trace( const Vector &a, const Vector &b, pmtrace_t &tr )
{
	gEngfuncs.pEventAPI->EV_PlayerTrace( (float *)&a, (float *)&b, PM_WORLD_ONLY | PM_STUDIO_IGNORE, -1, &tr );
}

// someone stands at pos (origin of a standing player): the floor under them starts a walk
static void Walk_Seed( const Vector &pos, int &budget )
{
	int cx = CellOf( pos.x ), cy = CellOf( pos.y );
	if( cx < 0 || cy < 0 || cx >= GRID || cy >= GRID )
		return;
	for( int l = 0; l < LAYERS; l++ )
		if( s_floor[cx][cy][l] != NO_FLOOR && fabsf( s_floor[cx][cy][l] - pos.z ) < 80.0f )
			return; // known
	pmtrace_t tr;
	Vector start = pos, center( CellCenter( cx ), CellCenter( cy ), pos.z );
	Walk_Trace( start, center, tr ); budget--;
	if( tr.startsolid || tr.allsolid || tr.fraction < 1.0f )
		return; // try again from somewhere else
	Walk_Trace( center, center - Vector( 0, 0, 256 ), tr ); budget--;
	if( tr.startsolid || tr.fraction >= 1.0f )
		return;
	Walk_Add( cx, cy, tr.endpos[2] );
}

static void Walk_Step( int &budget )
{
	static const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	int checked = 0;
	while( budget > 0 && s_queueHead < s_queue.size( ))
	{
		if( s_deadline && ( ++checked & 7 ) == 0 && std::chrono::steady_clock::now() >= *s_deadline )
			break;
		walk_node_t n = s_queue[s_queueHead++];
		Vector p( CellCenter( n.x ), CellCenter( n.y ), (float)s_floor[n.x][n.y][n.layer] );
		pmtrace_t tr;
		Walk_Trace( p, p + Vector( 0, 0, 56 ), tr ); budget--;
		if( tr.startsolid )
			continue;
		Vector top( tr.endpos[0], tr.endpos[1], tr.endpos[2] );
		for( int d = 0; d < 4; d++ )
		{
			int nx = n.x + dirs[d][0], ny = n.y + dirs[d][1];
			if( nx < 0 || ny < 0 || nx >= GRID || ny >= GRID )
				continue;
			Walk_Trace( top, top + Vector( dirs[d][0] * CELL, dirs[d][1] * CELL, 0.0f ), tr ); budget--;
			if( tr.fraction < 1.0f || tr.startsolid )
				continue;
			Vector over( tr.endpos[0], tr.endpos[1], tr.endpos[2] );
			Walk_Trace( over, over - Vector( 0, 0, 2048 ), tr ); budget--;
			if( tr.startsolid || tr.fraction >= 1.0f || tr.plane.normal[2] < 0.7f )
				continue; // the void, or a slope nobody stands on
			Walk_Add( nx, ny, tr.endpos[2] );
		}
	}
}

static void Walk_Frame( float flTime )
{
	const char *map = gEngfuncs.pfnGetLevelName();
	if( !map || !map[0] )
		return;
	if( strcmp( map, s_walkMap ))
		Walk_Reset( map );

	// work until the time is up (checked every few traces): a fast Mac maps a level in about a second
	int budget = 1 << 30;
	auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds( (long)( WALK_MS_PER_FRAME * 1000 ));
	s_deadline = &deadline;
	gEngfuncs.pEventAPI->EV_SetUpPlayerPrediction( false, true );
	gEngfuncs.pEventAPI->EV_PushPMStates();
	gEngfuncs.pEventAPI->EV_SetSolidPlayers( -1 );
	gEngfuncs.pEventAPI->EV_SetTraceHull( 1 ); // crouched: gets into vents too

	cl_entity_t *me = gEngfuncs.GetLocalPlayer();
	if( me )
		Walk_Seed( me->origin, budget );
	int team = g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber;
	for( int i = 1; i <= MAX_PLAYERS && budget > 0; i++ )
	{
		if( i == gHUD.m_Scoreboard.m_iPlayerNum || g_PlayerExtraInfo[i].dead || g_PlayerExtraInfo[i].teamnumber != team )
			continue;
		if( g_PlayerExtraInfo[i].origin.x == 0 && g_PlayerExtraInfo[i].origin.y == 0 )
			continue;
		Walk_Seed( g_PlayerExtraInfo[i].origin, budget );
	}
	Walk_Step( budget );
	gEngfuncs.pEventAPI->EV_PopPMStates();
	s_deadline = NULL;

	// all done (nothing left to try) and more than in the file: kept for the next time
	if( s_queueHead >= s_queue.size() && s_cells > s_savedCells + 16 )
		Walk_Save();
}

// the picture: your floor (near your height) bright, other floors dim, outlines where it ends
static void Walk_Paint( float myZ )
{
	for( int y = 0; y < GRID; y++ )
	{
		for( int x = 0; x < GRID; x++ )
		{
			// texture rows run with world y downwards (north up when the radar doesn't turn)
			byte *px = &s_pixels[(( GRID - 1 - y ) * GRID + x ) * 4];
			int best = -1;
			float bestDist = 1e9f;
			for( int l = 0; l < LAYERS && s_floor[x][y][l] != NO_FLOOR; l++ )
			{
				float d = fabsf( s_floor[x][y][l] - myZ );
				if( d < bestDist ) { bestDist = d; best = l; }
			}
			if( best < 0 )
			{
				px[0] = px[1] = px[2] = px[3] = 0;
				continue;
			}
			bool edge = false;
			static const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
			for( int d = 0; d < 4 && !edge; d++ )
			{
				int nx = x + dirs[d][0], ny = y + dirs[d][1];
				edge = nx < 0 || ny < 0 || nx >= GRID || ny >= GRID || s_floor[nx][ny][0] == NO_FLOOR;
			}
			bool mine = bestDist < 100.0f;
			// dark floor with light walls (like the overview pictures): stands out on the green radar
			byte v = edge ? ( mine ? 235 : 150 ) : ( mine ? 45 : 30 );
			px[0] = v; px[1] = v; px[2] = (byte)( v * 0.9f );
			px[3] = mine ? ( edge ? 255 : 215 ) : ( edge ? 160 : 110 );
		}
	}
}

static bool Walk_Texture( float flTime, float myZ )
{
	if( s_cells < 8 )
		return false;
	bool grown = s_cells != s_texCells && ( flTime - s_texTime > 0.5f || flTime < s_texTime );
	bool moved = fabsf( myZ - s_texZ ) > 40.0f && ( flTime - s_texTime > 0.15f || flTime < s_texTime );
	if( !s_texture || grown || moved )
	{
		Walk_Paint( myZ );
		texFlags_t flags = (texFlags_t)( TF_NOMIPMAP | TF_CLAMP | TF_HAS_ALPHA | ( s_texture ? TF_UPDATE : 0 ));
		int tex = gRenderAPI.GL_CreateTexture( "*radar_walkmap", GRID, GRID, s_pixels, flags );
		if( tex ) s_texture = tex;
		s_texCells = s_cells;
		s_texZ = myZ;
		s_texTime = flTime;
	}
	return s_texture != 0;
}

struct clip_vert_t { float x, y, u, v; };

// a piece of the map (radar coordinates, centre 0,0) cut to the round radar and drawn
static void DrawClipped( const clip_vert_t *in, int count, float radius, float cx, float cy, float scale )
{
	clip_vert_t a[CLIP_SIDES + 8], b[CLIP_SIDES + 8];
	int n = count;
	memcpy( a, in, sizeof( clip_vert_t ) * count );
	const float d = radius * cosf( M_PI / CLIP_SIDES );
	for( int s = 0; s < CLIP_SIDES && n >= 3; s++ )
	{
		float ang = s * 2.0f * M_PI / CLIP_SIDES;
		float nx = cosf( ang ), ny = sinf( ang );
		int m = 0;
		for( int i = 0; i < n; i++ )
		{
			const clip_vert_t &p = a[i], &q = a[( i + 1 ) % n];
			float dp = p.x * nx + p.y * ny - d, dq = q.x * nx + q.y * ny - d;
			if( dp <= 0 ) b[m++] = p;
			if(( dp < 0 && dq > 0 ) || ( dp > 0 && dq < 0 ))
			{
				float t = dp / ( dp - dq );
				clip_vert_t r = { p.x + ( q.x - p.x ) * t, p.y + ( q.y - p.y ) * t, p.u + ( q.u - p.u ) * t, p.v + ( q.v - p.v ) * t };
				b[m++] = r;
			}
			if( m >= CLIP_SIDES + 6 ) break;
		}
		n = m;
		memcpy( a, b, sizeof( clip_vert_t ) * n );
	}
	if( n < 3 )
		return;
	gEngfuncs.pTriAPI->Begin( TRI_TRIANGLE_FAN );
	for( int i = 0; i < n; i++ )
	{
		gEngfuncs.pTriAPI->TexCoord2f( a[i].u, a[i].v );
		gEngfuncs.pTriAPI->Vertex3f(( cx + a[i].x ) * scale, ( cy + a[i].y ) * scale, 0 );
	}
	gEngfuncs.pTriAPI->End();
}

// world rectangle corners (with their picture coordinates) to radar coordinates, then drawn
struct radar_view_t { Vector2D me; float sy, cy, units, radius, center, scale; };

static void DrawWorldQuad( const radar_view_t &v, const float world[4][2], const float uv[4][2] )
{
	clip_vert_t q[4];
	float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
	for( int i = 0; i < 4; i++ )
	{
		float dx = world[i][0] - v.me.x, dy = world[i][1] - v.me.y;
		q[i].x = ( v.sy * dx - v.cy * dy ) / v.units;
		q[i].y = -( v.cy * dx + v.sy * dy ) / v.units;
		q[i].u = uv[i][0];
		q[i].v = uv[i][1];
		minx = min( minx, q[i].x ); maxx = max( maxx, q[i].x );
		miny = min( miny, q[i].y ); maxy = max( maxy, q[i].y );
	}
	if( maxx < -v.radius || minx > v.radius || maxy < -v.radius || miny > v.radius )
		return;
	DrawClipped( q, 4, v.radius, v.center, v.center, v.scale );
}

void CHudRadar::DrawMap( float flTime )
{
	int mode = (int)cl_radar_map->value;
	if( mode <= 0 || !bUseRenderAPI )
		return;

	radar_view_t v;
	v.me = gHUD.m_vecOrigin.Make2D();
	float yaw = DEG2RAD( gHUD.m_vecAngles.y );
	v.sy = sinf( yaw );
	v.cy = cosf( yaw );
	v.units = 32.0f / max( 0.5f, min( cl_radar_zoom->value, 4.0f ));
	v.radius = iMaxRadius - 3;
	v.center = iMaxRadius;
	v.scale = gHUD.m_flScale;
	float alpha = max( 0.1f, min( cl_radar_map_alpha->value, 1.0f ));

	gEngfuncs.pTriAPI->CullFace( TRI_NONE );

	// the picture made for the spectators' map, when the map has one
	CHudSpectator &spec = gHUD.m_Spectator;
	const char *level = gEngfuncs.pfnGetLevelName();
	if( mode == 1 && level && strlen( level ) > 9 && strcmp( spec.m_OverviewData.map, level ))
	{
		spec.ParseOverviewFile();
		spec.LoadMapSprites();
	}
	model_t *sprite = spec.m_MapSprite;
	if( mode == 1 && sprite && spec.m_OverviewData.layers > 0 && spec.m_OverviewData.zoom > 0.0f )
	{
		int i = (int)sqrtf( sprite->numframes / 12 );
		int xTiles = i * 4, yTiles = i * 3;
		if( xTiles * yTiles > sprite->numframes || xTiles <= 0 )
			return;
		const overviewInfo_t &ov = spec.m_OverviewData;
		float hx = 4096.0f / ov.zoom, hy = 4096.0f / ( ov.zoom * 4.0f / 3.0f );
		gEngfuncs.pTriAPI->RenderMode( kRenderTransTexture );
		gEngfuncs.pTriAPI->Color4f( 1.0f, 1.0f, 1.0f, alpha );
		int frame = 0;
		if( ov.rotated )
		{
			float xStep = 2 * hx / xTiles, yStep = -2 * hy / yTiles;
			float y = ov.origin[1] + hy;
			for( int iy = 0; iy < yTiles; iy++, y += yStep )
			{
				float x = ov.origin[0] - hx;
				for( int ix = 0; ix < xTiles; ix++, x += xStep, frame++ )
				{
					const float w[4][2] = { { x, y }, { x + xStep, y }, { x + xStep, y + yStep }, { x, y + yStep } };
					const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
					gEngfuncs.pTriAPI->SpriteTexture( sprite, frame );
					DrawWorldQuad( v, w, uv );
				}
			}
		}
		else
		{
			float xStep = -2 * hx / xTiles, yStep = -2 * hy / yTiles;
			float x = ov.origin[0] + hy;
			for( int row = 0; row < yTiles; row++, x += xStep )
			{
				float y = ov.origin[1] + hx;
				for( int col = 0; col < xTiles; col++, y += yStep, frame++ )
				{
					const float w[4][2] = { { x, y }, { x + xStep, y }, { x + xStep, y + yStep }, { x, y + yStep } };
					const float uv[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } };
					gEngfuncs.pTriAPI->SpriteTexture( sprite, frame );
					DrawWorldQuad( v, w, uv );
				}
			}
		}
		return;
	}

	// no picture: the places you can walk
	Walk_Frame( flTime );
	if( !Walk_Texture( flTime, gHUD.m_vecOrigin.z ))
		return;
	gEngfuncs.pTriAPI->RenderMode( kRenderTransTexture );
	gEngfuncs.pTriAPI->Color4f( 1.0f, 1.0f, 1.0f, alpha );
	gRenderAPI.GL_Bind( 0, s_texture );
	const float w[4][2] = { { -HALF_WORLD, HALF_WORLD }, { HALF_WORLD, HALF_WORLD }, { HALF_WORLD, -HALF_WORLD }, { -HALF_WORLD, -HALF_WORLD } };
	const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	DrawWorldQuad( v, w, uv );
}
