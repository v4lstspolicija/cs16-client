/*
perf.cpp - cl_perf: a small see-through performance panel under the radar (top left)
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
#define PERF_GRAPH 120 // frames shown (and counted for the numbers)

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

	// the last 2 seconds or so for the numbers and the graph (the newest PERF_GRAPH frames)
	const int n = min( s_count, PERF_GRAPH );
	float sum = 0.0f, worst = 0.0f;
	for( int i = 0; i < n; i++ )
	{
		float f = s_frame[( s_head - n + i + PERF_SAMPLES ) % PERF_SAMPLES];
		sum += f;
		worst = max( worst, f );
	}
	float avg = sum / n;

	char line1[64], line2[64] = "";
	snprintf( line1, sizeof( line1 ), "%d fps  low %d", (int)( 1.0f / avg + 0.5f ), (int)( 1.0f / worst + 0.5f ));

	net_status_t ns;
	memset( &ns, 0, sizeof( ns ));
	if( gEngfuncs.pNetAPI && gEngfuncs.pNetAPI->Status )
		gEngfuncs.pNetAPI->Status( &ns );
	if( ns.connected )
		snprintf( line2, sizeof( line2 ), "ping %d  loss %d%%", (int)( ns.latency * 1000.0 + 0.5 ), ns.packet_loss );

	// top left, under the radar and its place name: the corner nothing else uses (top right has the
	// kill messages, bottom right the weapon pickups, bottom left the chat); small and see-through
	int lh = gHUD.m_scrinfo.iCharHeight ? gHUD.m_scrinfo.iCharHeight : 14;
	const int gh = 24, pad = 5;
	int tw = max( DrawUtils::ConsoleStringLen( line1 ), line2[0] ? DrawUtils::ConsoleStringLen( line2 ) : 0 );
	int w = max( PERF_GRAPH, tw ) + pad * 2;
	int h = pad + lh + ( line2[0] ? lh : 0 ) + 3 + gh + pad;
	int x = 6;
	int y = gHUD.m_Radar.m_hRadar.rect.Height() + 10 + lh + 8;

	FillRGBABlend( x, y, w, h, 0, 0, 0, 70 );
	DrawUtils::SetConsoleTextColor( (unsigned char)200, (unsigned char)200, (unsigned char)200 );
	DrawUtils::DrawConsoleString( x + pad, y + pad, line1 );
	if( line2[0] )
	{
		DrawUtils::SetConsoleTextColor( (unsigned char)200, (unsigned char)200, (unsigned char)200 );
		DrawUtils::DrawConsoleString( x + pad, y + pad + lh, line2 );
	}

	// one bar per frame, oldest on the left, 0 - 33 ms high: green up to 60 fps, yellow to 30, red
	int gx = x + w - pad - PERF_GRAPH, gy = y + h - pad - gh;
	FillRGBABlend( gx, gy + gh - (int)( gh * 16.7f / 33.3f ), PERF_GRAPH, 1, 255, 255, 255, 40 ); // 60 fps line
	for( int i = 0; i < n; i++ )
	{
		float f = s_frame[( s_head - n + i + PERF_SAMPLES ) % PERF_SAMPLES];
		int bh = max( 1, min( gh, (int)( gh * f / 0.0333f )));
		int r = f > 0.0167f ? 255 : 60, g = f > 0.0333f ? 60 : 220;
		FillRGBABlend( gx + PERF_GRAPH - n + i, gy + gh - bh, 1, bh, r, g, 60, 130 );
	}
}
