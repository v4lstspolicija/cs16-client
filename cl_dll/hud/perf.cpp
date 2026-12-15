/*
perf.cpp - cl_perf: a small performance panel at the top of the screen
Copyright (C) 2026

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

The frames per second (and the slowest frame of the last seconds), the time of each frame as a
graph, and on a server the ping and lost packets. cl_perf 0 (default) off, 1 on.
*/

#include "hud.h"
#include "cl_util.h"
#include "draw_util.h"
#include "net_api.h"

#define PERF_SAMPLES 200

static float s_frame[PERF_SAMPLES]; // seconds, newest at s_head - 1
static int s_head, s_count;
static double s_last;
static cvar_t *cl_perf;

void Perf_Init( void )
{
	cl_perf = CVAR_CREATE( "cl_perf", "0", FCVAR_ARCHIVE );
}

void Perf_Draw( void )
{
	double now = gEngfuncs.GetAbsoluteTime();
	float dt = s_last > 0.0 ? (float)( now - s_last ) : 0.0f;
	s_last = now;
	if( dt > 0.0f && dt < 1.0f )
	{
		s_frame[s_head] = dt;
		s_head = ( s_head + 1 ) % PERF_SAMPLES;
		if( s_count < PERF_SAMPLES ) s_count++;
	}
	if( !cl_perf || cl_perf->value <= 0.0f || s_count < 2 )
		return;

	float sum = 0.0f, worst = 0.0f;
	for( int i = 0; i < s_count; i++ )
	{
		sum += s_frame[i];
		worst = max( worst, s_frame[i] );
	}
	float avg = sum / s_count;

	const int w = PERF_SAMPLES + 16, gh = 36;
	const int x = ( ScreenWidth - w ) / 2, y = 4;
	char line1[128], line2[128] = "";
	snprintf( line1, sizeof( line1 ), "FPS %d   slowest %d   frame %.1f ms", (int)( 1.0f / avg + 0.5f ), (int)( 1.0f / worst + 0.5f ), avg * 1000.0f );

	net_status_t ns;
	memset( &ns, 0, sizeof( ns ));
	if( gEngfuncs.pNetAPI && gEngfuncs.pNetAPI->Status )
		gEngfuncs.pNetAPI->Status( &ns );
	if( ns.connected )
		snprintf( line2, sizeof( line2 ), "Ping %d ms   lost %d%%", (int)( ns.latency * 1000.0 + 0.5 ), ns.packet_loss );

	int lh = gHUD.m_scrinfo.iCharHeight ? gHUD.m_scrinfo.iCharHeight : 14;
	int h = 6 + lh + ( line2[0] ? lh : 0 ) + 4 + gh + 6;
	FillRGBABlend( x, y, w, h, 0, 0, 0, 150 );
	DrawUtils::DrawConsoleString( x + 8, y + 4, line1 );
	if( line2[0] )
		DrawUtils::DrawConsoleString( x + 8, y + 4 + lh, line2 );

	// one bar per frame, oldest on the left: 0 - 33 ms high; green up to 60 fps, yellow to 30, red
	int gy = y + h - 6 - gh;
	FillRGBABlend( x + 8, gy + gh - (int)( gh * 16.7f / 33.3f ), PERF_SAMPLES, 1, 255, 255, 255, 60 ); // 60 fps line
	for( int i = 0; i < s_count; i++ )
	{
		float f = s_frame[( s_head - s_count + i + PERF_SAMPLES ) % PERF_SAMPLES];
		int bh = max( 1, min( gh, (int)( gh * f / 0.0333f )));
		int r = f > 0.0333f ? 255 : ( f > 0.0167f ? 255 : 60 ), g = f > 0.0333f ? 60 : 220;
		FillRGBABlend( x + 8 + i, gy + gh - bh, 1, bh, r, g, 60, 200 );
	}
}
