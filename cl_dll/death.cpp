/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
//
// death notice
//
#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"

#include <string.h>
#include <stdio.h>
#include "draw_util.h"
#include "strl.h"

float color[3];

struct DeathNoticeItem {
	char szKiller[MAX_PLAYER_NAME_LENGTH*2];
	char szVictim[MAX_PLAYER_NAME_LENGTH*2];
	int iId;	// the index number of the associated sprite
	bool bSuicide;
	bool bTeamKill;
	bool bNonPlayerKill;
	float flDisplayTime;
	float *KillerColor;
	float *VictimColor;
	int iHeadShotId;
	char szAssist[MAX_PLAYER_NAME_LENGTH*2]; // the teammate who helped ("" none)
	float *AssistColor;
	char szHow[64]; // "(wall, no scope)"
	bool bOwn;      // the local player killed or died
};

#define MAX_DEATHNOTICES	10 // room; hud_deathnotice_max lines are shown

// what ReGameDLL servers add to DeathMsg (mp_deathmsg_flags; gamerules.h there)
enum { DEATH_POSITION = 1, DEATH_ASSIST = 2, DEATH_RARITY = 4 };
static const struct { int bit; const char *text; } s_DeathHow[] =
{
	{ 0x008, "wall" }, { 0x004, "no scope" }, { 0x010, "smoke" }, { 0x002, "blind" },
	{ 0x200, "in the air" }, { 0x020, "flash help" }, { 0x100, "revenge" },
};

#define DEATHNOTICE_TOP		32

DeathNoticeItem rgDeathNoticeList[ MAX_DEATHNOTICES + 1 ];

cvar_t *cl_killsound;
cvar_t *cl_killsound_path;

int CHudDeathNotice :: Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( gHUD.m_DeathNotice, DeathMsg );

	hud_deathnotice_time = CVAR_CREATE( "hud_deathnotice_time", "6", FCVAR_ARCHIVE );
	hud_deathnotice_max = CVAR_CREATE( "hud_deathnotice_max", "4", FCVAR_ARCHIVE );
	hud_deathnotice_info = CVAR_CREATE( "hud_deathnotice_info", "0", FCVAR_ARCHIVE );
	hud_deathnotice_own = CVAR_CREATE( "hud_deathnotice_own", "0", FCVAR_ARCHIVE );
	cl_killsound = CVAR_CREATE( "cl_killsound", "0", FCVAR_ARCHIVE );
	cl_killsound_path = CVAR_CREATE( "cl_killsound_path", "buttons/bell1.wav", FCVAR_ARCHIVE );
	m_iFlags = 0;

	return 1;
}


void CHudDeathNotice :: InitHUDData( void )
{
	memset( rgDeathNoticeList, 0, sizeof(rgDeathNoticeList) );
}


int CHudDeathNotice :: VidInit( void )
{
	m_HUD_d_skull = gHUD.GetSpriteIndex( "d_skull" );
	m_HUD_d_headshot = gHUD.GetSpriteIndex("d_headshot");

	return 1;
}

int CHudDeathNotice :: Draw( float flTime )
{
	int x, y, r, g, b, i;

	for( i = 0; i < MAX_DEATHNOTICES; i++ )
	{
		if ( rgDeathNoticeList[i].iId == 0 )
			break;  // we've gone through them all

		if ( rgDeathNoticeList[i].flDisplayTime < flTime )
		{ // display time has expired
			// remove the current item from the list
			memmove( &rgDeathNoticeList[i], &rgDeathNoticeList[i+1], sizeof(DeathNoticeItem) * (MAX_DEATHNOTICES - i) );
			i--;  // continue on the next item;  stop the counter getting incremented
			continue;
		}

		rgDeathNoticeList[i].flDisplayTime = min( rgDeathNoticeList[i].flDisplayTime, flTime + hud_deathnotice_time->value ); // (the clock went back: a new map)

		// Hide when scoreboard drawing. It will break triapi
		//if ( gViewPort && gViewPort->AllowedToPrintText() )
		//if ( !gHUD.m_iNoConsolePrint )
		{
			// line spacing follows the text size (hud_textsize), at least the old 20
			int lw = 0, lh = 0;
			DrawUtils::ConsoleStringSize( "M", &lw, &lh );
			int gap = max( 20, lh + 4 );
			// Draw the death notice
			if( !g_iUser1 )
			{
				y = YRES(DEATHNOTICE_TOP) + 2 + (gap * i);  //!!!
			}
			else
			{
				y = ScreenHeight / 5 + 2 + (gap * i);
			}

			int id = (rgDeathNoticeList[i].iId == -1) ? m_HUD_d_skull : rgDeathNoticeList[i].iId;
			x = ScreenWidth - DrawUtils::ConsoleStringLen(rgDeathNoticeList[i].szVictim) - (gHUD.GetSpriteRect(id).Width());
			if( rgDeathNoticeList[i].iHeadShotId )
				x -= gHUD.GetSpriteRect(m_HUD_d_headshot).Width();

			bool info = hud_deathnotice_info->value != 0.0f;
			const char *assist = info ? rgDeathNoticeList[i].szAssist : "";
			const char *how = info ? rgDeathNoticeList[i].szHow : "";
			if( *assist )
				x -= DrawUtils::ConsoleStringLen( " + " ) + DrawUtils::ConsoleStringLen( assist );
			if( *how )
				x -= 10 + DrawUtils::ConsoleStringLen( how );

			if( hud_deathnotice_own->value && rgDeathNoticeList[i].bOwn )
			{
				int left = x - 6;
				if( !rgDeathNoticeList[i].bSuicide )
					left -= 5 + DrawUtils::ConsoleStringLen( rgDeathNoticeList[i].szKiller );
				FillRGBABlend( left, y - 2, ScreenWidth - left, gap - 1, 0, 0, 0, 130 );
			}

			if ( !rgDeathNoticeList[i].bSuicide )
			{
				x -= (5 + DrawUtils::ConsoleStringLen( rgDeathNoticeList[i].szKiller ) );

				// Draw killers name
				if ( rgDeathNoticeList[i].KillerColor )
					DrawUtils::SetConsoleTextColor( rgDeathNoticeList[i].KillerColor[0], rgDeathNoticeList[i].KillerColor[1], rgDeathNoticeList[i].KillerColor[2] );
				x = DrawUtils::DrawConsoleString( x, y, rgDeathNoticeList[i].szKiller );
				if( !*assist ) x += 5;
			}
			if( *assist )
			{
				DrawUtils::SetConsoleTextColor( 0.8f, 0.8f, 0.8f );
				x = DrawUtils::DrawConsoleString( x, y, " + " );
				if( rgDeathNoticeList[i].AssistColor )
					DrawUtils::SetConsoleTextColor( rgDeathNoticeList[i].AssistColor[0], rgDeathNoticeList[i].AssistColor[1], rgDeathNoticeList[i].AssistColor[2] );
				x = 5 + DrawUtils::DrawConsoleString( x, y, assist );
			}

			r = 255;  g = 80;	b = 0;
			if ( rgDeathNoticeList[i].bTeamKill )
			{
				r = 10;	g = 240; b = 10;  // display it in sickly green
			}

			// Draw death weapon
			SPR_Set( gHUD.GetSprite(id), r, g, b );
			SPR_DrawAdditive( 0, x, y, &gHUD.GetSpriteRect(id) );

			x += (gHUD.GetSpriteRect(id).Width());

			if( rgDeathNoticeList[i].iHeadShotId)
			{
				SPR_Set( gHUD.GetSprite(m_HUD_d_headshot), r, g, b );
				SPR_DrawAdditive( 0, x, y, &gHUD.GetSpriteRect(m_HUD_d_headshot));
				x += (gHUD.GetSpriteRect(m_HUD_d_headshot).Width());
			}

			if( *how )
			{
				DrawUtils::SetConsoleTextColor( 0.8f, 0.8f, 0.8f );
				x = 5 + DrawUtils::DrawConsoleString( x + 5, y, how );
			}

			// Draw victims name (if it was a player that was killed)
			if (!rgDeathNoticeList[i].bNonPlayerKill)
			{
				if ( rgDeathNoticeList[i].VictimColor )
					DrawUtils::SetConsoleTextColor( rgDeathNoticeList[i].VictimColor[0], rgDeathNoticeList[i].VictimColor[1], rgDeathNoticeList[i].VictimColor[2] );
				x = DrawUtils::DrawConsoleString( x, y, rgDeathNoticeList[i].szVictim );
			}
		}
	}

	if( i == 0 )
		m_iFlags &= ~HUD_DRAW; // disable hud item

	return 1;
}

// This message handler may be better off elsewhere
int CHudDeathNotice :: MsgFunc_DeathMsg( const char *pszName, int iSize, void *pbuf )
{
	m_iFlags |= HUD_DRAW;

	BufferReader reader( pszName, pbuf, iSize );

	int killer = reader.ReadByte();
	int victim = reader.ReadByte();
	int headshot = reader.ReadByte();

	char killedwith[32];
	strlcpy( killedwith, "d_", sizeof( killedwith ) );
	strlcat( killedwith, reader.ReadString(), sizeof( killedwith ) );

	// ReGameDLL servers: where the victim fell, who helped, how rare the kill was
	int assister = 0, rarity = 0;
	int flags = reader.Eof() ? 0 : reader.ReadLong();
	if( reader.Bad() ) flags = 0;
	if( flags & DEATH_POSITION )
	{
		Vector pos = reader.ReadCoordVector();
		if( !reader.Bad() ) gHUD.m_Radar.AddDeath( victim, pos );
	}
	if( flags & DEATH_ASSIST ) assister = reader.ReadByte();
	if( flags & DEATH_RARITY ) rarity = reader.ReadLong();
	if( reader.Bad() ) assister = rarity = 0;

	//if (gViewPort)
	//	gViewPort->DeathMsg( killer, victim );
	gHUD.m_Scoreboard.DeathMsg( killer, victim );

	gHUD.m_Spectator.DeathMessage(victim);
	int i, lines = max( 1, min( (int)hud_deathnotice_max->value, MAX_DEATHNOTICES ));
	for ( i = 0; i < MAX_DEATHNOTICES; i++ )
	{
		if ( rgDeathNoticeList[i].iId == 0 )
			break;
	}
	while ( i >= lines )
	{ // move the rest of the list forward to make room for this item
		memmove( rgDeathNoticeList, rgDeathNoticeList+1, sizeof(DeathNoticeItem) * MAX_DEATHNOTICES );
		i--;
	}

	//if (gViewPort)
		//gViewPort->GetAllPlayersInfo();
	gHUD.m_Scoreboard.GetAllPlayersInfo();

	// Get the Killer's name
	const char *killer_name = NULL;
	bool killer_this_player = false;
	if ( killer >= 1 && killer <= MAX_PLAYERS )
	{
		killer_name = g_PlayerInfoList[killer].name;
		killer_this_player = g_PlayerInfoList[killer].thisplayer;
	}

	if ( !killer_name )
	{
		killer_name = "";
		rgDeathNoticeList[i].szKiller[0] = 0;
	}
	else
	{
		rgDeathNoticeList[i].KillerColor = GetClientColor( killer );
		strlcpy( rgDeathNoticeList[i].szKiller, killer_name, sizeof( rgDeathNoticeList[i].szKiller ) );
	}

	// Get the Victim's name
	const char *victim_name = NULL;

	if ( victim >= 1 && victim <= MAX_PLAYERS )
		victim_name = g_PlayerInfoList[ victim ].name;

	if ( !victim_name )
	{
		victim_name = "";
		rgDeathNoticeList[i].szVictim[0] = 0;
	}
	else
	{
		rgDeathNoticeList[i].VictimColor = GetClientColor( victim );
		strlcpy( rgDeathNoticeList[i].szVictim, victim_name, sizeof( rgDeathNoticeList[i].szVictim ) );
	}

	int me = gHUD.m_Scoreboard.m_iPlayerNum;
	rgDeathNoticeList[i].bOwn = me > 0 && ( killer == me || victim == me );

	rgDeathNoticeList[i].szAssist[0] = rgDeathNoticeList[i].szHow[0] = 0;
	if( assister >= 1 && assister <= MAX_PLAYERS && assister != killer && g_PlayerInfoList[assister].name )
	{
		rgDeathNoticeList[i].AssistColor = GetClientColor( assister );
		strlcpy( rgDeathNoticeList[i].szAssist, g_PlayerInfoList[assister].name, sizeof( rgDeathNoticeList[i].szAssist ));
	}
	for( size_t k = 0; k < sizeof( s_DeathHow ) / sizeof( s_DeathHow[0] ); k++ )
	{
		if( !( rarity & s_DeathHow[k].bit )) continue;
		strlcat( rgDeathNoticeList[i].szHow, rgDeathNoticeList[i].szHow[0] ? ", " : "(", sizeof( rgDeathNoticeList[i].szHow ));
		strlcat( rgDeathNoticeList[i].szHow, s_DeathHow[k].text, sizeof( rgDeathNoticeList[i].szHow ));
	}
	if( rgDeathNoticeList[i].szHow[0] )
		strlcat( rgDeathNoticeList[i].szHow, ")", sizeof( rgDeathNoticeList[i].szHow ));

	// Is it a non-player object kill?
	// If victim is 255, the killer killed a specific, non-player object (like a sentrygun)
	if( victim == 255 )
	{
		rgDeathNoticeList[i].bNonPlayerKill = true;

		// Store the object's name in the Victim slot (skip the d_ bit)
		strlcpy( rgDeathNoticeList[i].szVictim, killedwith+2, sizeof( rgDeathNoticeList[i].szVictim ) );
	}
	else
	{
		if ( killer == victim || killer == 0 )
			rgDeathNoticeList[i].bSuicide = true;

		if ( !strncmp( killedwith, "d_teammate", sizeof(killedwith)  ) )
			rgDeathNoticeList[i].bTeamKill = true;
	}

	rgDeathNoticeList[i].iHeadShotId = headshot;

	// Find the sprite in the list
	int spr = gHUD.GetSpriteIndex( killedwith );

	rgDeathNoticeList[i].iId = spr;

	rgDeathNoticeList[i].flDisplayTime = gHUD.m_flTime + hud_deathnotice_time->value;

	// Play kill sound
	if ((killer_this_player || g_iUser2 == killer) &&
		!rgDeathNoticeList[i].bNonPlayerKill &&
		!rgDeathNoticeList[i].bSuicide &&
		cl_killsound->value > 0.0f)
	{
		PlaySound(cl_killsound_path->string, cl_killsound->value);
	}

	if (rgDeathNoticeList[i].bNonPlayerKill)
	{
		ConsolePrint( rgDeathNoticeList[i].szKiller );
		ConsolePrint( " killed a " );
		ConsolePrint( rgDeathNoticeList[i].szVictim );
		ConsolePrint( "\n" );
	}
	else
	{
		// record the death notice in the console
		if ( rgDeathNoticeList[i].bSuicide )
		{
			ConsolePrint( rgDeathNoticeList[i].szVictim );

			if ( !strncmp( killedwith, "d_world", sizeof(killedwith)  ) )
			{
				ConsolePrint( " died" );
			}
			else
			{
				ConsolePrint( " killed self" );
			}
		}
		else if ( rgDeathNoticeList[i].bTeamKill )
		{
			ConsolePrint( rgDeathNoticeList[i].szKiller );
			ConsolePrint( " killed his teammate " );
			ConsolePrint( rgDeathNoticeList[i].szVictim );
		}
		else
		{
			if( headshot )
				ConsolePrint( "*** ");
			ConsolePrint( rgDeathNoticeList[i].szKiller );
			ConsolePrint( " killed " );
			ConsolePrint( rgDeathNoticeList[i].szVictim );
		}

		if ( *killedwith && (*killedwith > 13 ) && strncmp( killedwith, "d_world", sizeof(killedwith) ) && !rgDeathNoticeList[i].bTeamKill )
		{
			if ( headshot )
				ConsolePrint(" with a headshot from ");
			else
				ConsolePrint(" with ");

			ConsolePrint( killedwith+2 ); // skip over the "d_" part
		}

		if( headshot ) ConsolePrint( " ***");
		ConsolePrint( "\n" );
	}

	return 1;
}

