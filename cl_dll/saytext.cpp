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
// saytext.cpp
//
// implementation of CHudSayText class
//

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"

#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "vgui_parser.h"
#include "draw_util.h"
#include "com_weapons.h"
#include "utlstring.h"
#include "strl.h"
//#include "vgui_TeamFortressViewport.h"

extern float *GetClientColor( int clientIndex );

#define MAX_LINES	5
#define MAX_CHARS_PER_LINE	1024  /* it can be less than this, depending on char size */

// allow 20 pixels on either side of the text
#define MAX_LINE_WIDTH  ( ScreenWidth - 40 )
#define LINE_START  10

static void StripSayTextControlCodes( const char *src, char *dst, int dstSize )
{
	if ( !src || dstSize <= 0 )
		return;

	int j = 0;
	for ( const char *p = src; *p && j < dstSize - 1; ++p )
	{
		if ( *p == '\x01' || *p == '\x02' || *p == '\x03' || *p == '\x04' )
			continue;

		dst[j++] = *p;
	}

	dst[j] = '\0';
}

// the chat's colors in the console too (con_chatcolors 1): the console knows 8 colors (^1..^7):
// \x01 normal -> the console's own color, \x04 green -> green, \x03 / the speaker's name -> the
// team's color (T red, CT cyan: the console's blue is too dark to read)
static char TeamConsoleColor( int clientIndex )
{
	if( clientIndex < 1 || clientIndex > MAX_PLAYERS )
		return '7';
	switch( g_PlayerExtraInfo[clientIndex].teamnumber )
	{
	case TEAM_TERRORIST: return '1';
	case TEAM_CT: return '5';
	default: return '7';
	}
}

static void ColorSayTextForConsole( const char *src, char *dst, int dstSize, int clientIndex )
{
	if( !src || dstSize <= 0 )
		return;
	const char *name = NULL;
	if( clientIndex > 0 && clientIndex <= MAX_PLAYERS && g_PlayerInfoList[clientIndex].name && g_PlayerInfoList[clientIndex].name[0] )
		name = g_PlayerInfoList[clientIndex].name;
	// the name in the team color, unless the message colors it itself
	const char *nameAt = name && !strchr( src, '\x03' ) ? strstr( src, name ) : NULL;
	size_t nameLen = nameAt ? strlen( name ) : 0;
	char team = TeamConsoleColor( clientIndex );
	bool colored = false;

	int j = 0;
	auto put = [&]( char c ) { if( j < dstSize - 1 ) dst[j++] = c; };
	auto color = [&]( char c ) { if( j < dstSize - 3 ) { dst[j++] = '^'; dst[j++] = c; colored = true; } };
	for( const char *p = src; *p && j < dstSize - 1; ++p )
	{
		if( p == nameAt )
		{
			color( team );
			for( size_t k = 0; k < nameLen && p[k]; k++ ) put( p[k] );
			p += nameLen - 1;
			color( '7' );
			continue;
		}
		switch( *p )
		{
		case '\x01': color( '7' ); continue;
		case '\x02': continue;
		case '\x03': color( team ); continue;
		case '\x04': color( '2' ); continue;
		}
		put( *p );
	}
	// back to the console's color before the line end
	if( colored && j > 0 && dst[j - 1] == '\n' )
	{
		j--;
		color( '7' );
		put( '\n' );
	}
	dst[j] = '\0';
}

static char g_szLineBuffer[ MAX_LINES + 1 ][ MAX_CHARS_PER_LINE ];
static float *g_pflNameColors[ MAX_LINES + 1 ];
static int g_iNameLengths[ MAX_LINES + 1 ];
static float flScrollTime = 0;  // the time at which the lines next scroll up

static int Y_START = 0;
static int line_height = 0;

// chat text size (from CSJS): hud_saytext_fontsize picks the console font size used for the chat
// (0 small, 1 medium, 2 large) and hud_saytext_scale scales it (1 to 2). -1 keeps the game's own size.
class ScopedSayTextFont
{
public:
	ScopedSayTextFont( cvar_t *chatFontSize, cvar_t *chatScale )
		: m_consoleFontSize( NULL ), m_hudTextScale( NULL ), m_originalFontSize( 0.0f ), m_originalTextScale( 1.0f )
	{
		if ( chatFontSize && chatFontSize->value >= 0.0f )
		{
			m_consoleFontSize = gEngfuncs.pfnGetCvarPointer( "con_fontsize" );
			if ( m_consoleFontSize )
			{
				m_originalFontSize = m_consoleFontSize->value;
				m_consoleFontSize->value = min( chatFontSize->value, 2.0f );
			}
		}
		if ( chatScale && chatScale->value >= 0.0f )
		{
			m_hudTextScale = gEngfuncs.pfnGetCvarPointer( "hud_textscale" );
			if ( m_hudTextScale )
			{
				m_originalTextScale = m_hudTextScale->value;
				m_hudTextScale->value = max( 1.0f, min( chatScale->value, 2.0f ));
			}
		}
	}

	~ScopedSayTextFont()
	{
		if ( m_consoleFontSize )
			m_consoleFontSize->value = m_originalFontSize;
		if ( m_hudTextScale )
			m_hudTextScale->value = m_originalTextScale;
	}

private:
	cvar_t *m_consoleFontSize;
	cvar_t *m_hudTextScale;
	float m_originalFontSize;
	float m_originalTextScale;
};

int CHudSayText :: Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( gHUD.m_SayText, SayText );

	InitHUDData();

	m_HUD_saytext =			gEngfuncs.pfnRegisterVariable( "hud_saytext_internal", "1", 0 );
	m_HUD_saytext_time =	gEngfuncs.pfnRegisterVariable( "hud_saytext_time", "5", 0 );
	m_HUD_saytext_console =	gEngfuncs.pfnRegisterVariable( "hud_saytext_console", "1", 0 );
	CVAR_CREATE( "con_chatcolors", "1", FCVAR_ARCHIVE ); // chat colors in the console too
	m_HUD_saytext_sound = gEngfuncs.pfnRegisterVariable( "hud_saytext_sound", "0", FCVAR_ARCHIVE );
	m_HUD_saytext_fontsize = gEngfuncs.pfnRegisterVariable( "hud_saytext_fontsize", "1", FCVAR_ARCHIVE );
	m_HUD_saytext_scale = gEngfuncs.pfnRegisterVariable( "hud_saytext_scale", "1", FCVAR_ARCHIVE );

	m_iFlags |= HUD_INTERMISSION; // is always drawn during an intermission

	return 1;
}


void CHudSayText :: InitHUDData( void )
{
	memset( g_szLineBuffer, 0, sizeof g_szLineBuffer );
	memset( g_pflNameColors, 0, sizeof g_pflNameColors );
	memset( g_iNameLengths, 0, sizeof g_iNameLengths );
}

int CHudSayText :: VidInit( void )
{
	return 1;
}


int ScrollTextUp( void )
{
	g_szLineBuffer[MAX_LINES][0] = 0;
	memmove( g_szLineBuffer[0], g_szLineBuffer[1], sizeof(g_szLineBuffer) - sizeof(g_szLineBuffer[0]) ); // overwrite the first line // -V512
	memmove( &g_pflNameColors[0], &g_pflNameColors[1], sizeof(g_pflNameColors) - sizeof(g_pflNameColors[0]) );
	memmove( &g_iNameLengths[0], &g_iNameLengths[1], sizeof(g_iNameLengths) - sizeof(g_iNameLengths[0]) );
	g_szLineBuffer[MAX_LINES-1][0] = 0;

	if ( g_szLineBuffer[0][0] == ' ' ) // also scroll up following lines
	{
		g_szLineBuffer[0][0] = 2;
		return 1 + ScrollTextUp();
	}

	return 1;
}

int CHudSayText :: Draw( float flTime )
{
	//if ( ( gViewPort && gViewPort->AllowedToPrintText() == FALSE) || !m_HUD_saytext->value )
	if ( !m_HUD_saytext->value )
		return 1;

	// once: the bigger chat (2 = largest font, drawn twice as big); older saved sizes never worked
	static bool s_bChatSizeChecked = false;
	if ( !s_bChatSizeChecked )
	{
		s_bChatSizeChecked = true;
		cvar_t *v2 = gEngfuncs.pfnRegisterVariable( "hud_saytext_v2", "0", FCVAR_ARCHIVE );
		if ( v2 && v2->value == 0.0f )
		{
			gEngfuncs.Cvar_SetValue( "hud_saytext_fontsize", 2 );
			gEngfuncs.Cvar_SetValue( "hud_saytext_scale", 2 );
			gEngfuncs.Cvar_SetValue( "hud_saytext_v2", 1 );
			gEngfuncs.Cvar_SetValue( "hud_fontscale", 1.5f ); // center / HUD messages a size up too
		}
		// 25.11.2026: the engine scales the whole HUD on Retina screens (hud_scale 0 = auto) and
		// draws this text in Verdana Bold like Windows (hud_ttf): the sizes made bigger by hand
		// to make up for the tiny HUD go back to normal, or they'd be twice too big now
		cvar_t *v3 = gEngfuncs.pfnRegisterVariable( "hud_saytext_v3", "0", FCVAR_ARCHIVE );
		if ( v3 && v3->value == 0.0f )
		{
			gEngfuncs.Cvar_SetValue( "hud_saytext_scale", 1 );
			gEngfuncs.Cvar_SetValue( "hud_saytext_fontsize", 1 );
			gEngfuncs.Cvar_SetValue( "hud_fontscale", 1.0f );
			gEngfuncs.Cvar_SetValue( "hud_textsize", 1.0f );
			gEngfuncs.Cvar_SetValue( "hud_saytext_v3", 1 );
		}
	}

	// the chat's own size; its first line moves up with the line height (CSJS)
	ScopedSayTextFont font( m_HUD_saytext_fontsize, m_HUD_saytext_scale );
	int line_width = 0;
	DrawUtils::ConsoleStringSize( "M", &line_width, &line_height );
	int y = ( g_iUser1 ? ScreenHeight * 4 / 5 : ScreenHeight - 60 ) - ( line_height * ( MAX_LINES + 1 ));

	// make sure the scrolltime is within reasonable bounds,  to guard against the clock being reset
	flScrollTime = min( flScrollTime, flTime + m_HUD_saytext_time->value );

	// make sure the scrolltime is within reasonable bounds,  to guard against the clock being reset
	flScrollTime = min( flScrollTime, flTime + m_HUD_saytext_time->value );

	if ( flScrollTime <= flTime )
	{
		if ( *g_szLineBuffer[0] )
		{
			flScrollTime = flTime + m_HUD_saytext_time->value;
			// push the console up
			ScrollTextUp();
		}
		else
		{ // buffer is empty,  just disable drawing of this section
			m_iFlags &= ~HUD_DRAW;
		}
	}
	
	for (int i = 0; i < MAX_LINES; i++)
	{
		if (!g_szLineBuffer[i][0]) // skip empty string
			continue;

		int current_x = LINE_START;
		const char* text = g_szLineBuffer[i];
		size_t length = strlen(text);

		// default color if not set
		DrawUtils::SetConsoleTextColor(g_ColorYellow[0], g_ColorYellow[1], g_ColorYellow[2]);

		// buffer for accumulating characters of the same color
		char color_buffer[256] = {0};
		size_t buffer_pos = 0;

		for (size_t c = 0; c < length; c++)
		{
			// color code parse
			// '\x01' - normal (yellow); '\0x03' - teamcolor (R GREY B); '\x04' - green
			if (text[c] == '\x01' || text[c] == '\x03' || text[c] == '\x04')
			{
				// if there are characters in the buffer, we draw them with the current color
				if (buffer_pos > 0)
				{
					color_buffer[buffer_pos] = '\x00';
					current_x = DrawUtils::DrawConsoleString(current_x, y, color_buffer);
					buffer_pos = 0;
				}

				// switch to color code
				char color_code = text[c];
				switch (color_code)
				{
					case '\x01': // yellow normal
						DrawUtils::SetConsoleTextColor(g_ColorYellow[0], g_ColorYellow[1], g_ColorYellow[2]);
						break;
					case '\x03': // team color
						if (g_pflNameColors[i])
						{
							DrawUtils::SetConsoleTextColor(g_pflNameColors[i][0], g_pflNameColors[i][1], g_pflNameColors[i][2]);
						}
						break;
					case '\x04': // green
						DrawUtils::SetConsoleTextColor(g_ColorGreen[0], g_ColorGreen[1], g_ColorGreen[2]);
						break;
				}
				continue;
			}

			// add char to buf
			if (buffer_pos < sizeof(color_buffer) - 1)
			{
				color_buffer[buffer_pos++] = text[c];
			}
		}

		// draw the remaining characters
		if (buffer_pos > 0)
		{
			color_buffer[buffer_pos] = '\x00';
			DrawUtils::DrawConsoleString(current_x, y, color_buffer);
		}

		y += line_height;
	}
	
	return 1;
}

struct
{
	const char key[32];
	const char value[64];
	int numArgs;
	bool allowDead;
} sayTextFmt[] =
{
	{
		"#Cstrike_Chat_CT",
		"\x03(Counter-Terrorist) %s1 : \x01%s2",
		2, true
	},
	{
		"#Cstrike_Chat_T",
		"\x03(Terrorist) %s1 : \x01%s2",
		2, true
	},
	{
		"#Cstrike_Chat_CT_Dead",
		"\x03*DEAD*(Counter-Terrorist) %s1 : \x01%s2",
		2, false
	},
	{
		"#Cstrike_Chat_T_Dead",
		"\x03*DEAD*(Terrorist) %s1 : \x01%s2",
		2, false
	},
	{
		"#Cstrike_Chat_Spec",
		"\x03(Spectator) %s1 : \x03%s2",
		2, false
	},
	{
		"#Cstrike_Chat_All",
		"\x03%s1 : \x01%s2",
		2, true
	},
	{
		"#Cstrike_Chat_AllDead",
		"\x03*DEAD* %s1: \x01%s2",
		2, false
	},
	{
		"#Cstrike_Chat_AllSpec",
		"\x03*SPEC* %s1: \x03%s2",
		2, false
	},
	{
		"#Cstrike_Name_Change",
		"\x03* %s1 changed name to %s2",
		2, true
	},
	{
		"#Cstrike_Chat_T_Loc",
		"\x03*(Terrorist) %s1 @ %s3 : \x01%s2",
		3, true
	},
	{
		"#Cstrike_Chat_CT_Loc",
		"\x03*(Counter-Terrorist) %s1 @ %s3 : \x01%s2",
		3, true
	},
	{
		"#Spec_PlayerItem",
		"%s1",
		1, true
	},
};

int CHudSayText :: MsgFunc_SayText( const char *pszName, int iSize, void *pbuf )
{
	BufferReader reader( pszName, pbuf, iSize );
	int client_index, argc, numArgs;		// the client who spoke the message
	CUtlString fmt;
	CUtlString argv[3];
	const char *fmt_tran = nullptr;
	bool allowDead, replaceFirstArgToName;

	client_index = reader.ReadByte();

	// find all arguments
	fmt = reader.ReadString();

	for( argc = 0; argc < 3; argc++ )
	{
		const char *arg = reader.ReadString();
		if( !arg[0] && !reader.Valid() )
			break;

		argv[argc] = arg;
	}

	// see if argv[0] is translatable
	if( fmt[0] == '#' )
	{
		for( int i = 0; i < sizeof( sayTextFmt ) / sizeof( sayTextFmt[0] ); i++ )
		{
			if( !strcasecmp( fmt, sayTextFmt[i].key )) // (some plugins send "#cstrike_chat_alldead")
			{
				fmt_tran = (char*)sayTextFmt[i].value;
				allowDead = sayTextFmt[i].allowDead;
				numArgs = sayTextFmt[i].numArgs;
				break;
			}
		}
	}

	// chat processors put their own tags or a colour code in front of the token:
	// "[STEAM VIP] [H-] [Unranked] #Cstrike_Chat_AllDead", "\x01#Spec_PlayerItem". The Steam game
	// translates the token where it stands; keep the text around it (raw "#Cstrike_..." was shown)
	static char wrapBuf[1024];
	if( !fmt_tran )
	{
		const char *f = fmt.Get();
		for( const char *h = strchr( f, '#' ); h && !fmt_tran; h = strchr( h + 1, '#' ))
		{
			for( int i = 0; i < sizeof( sayTextFmt ) / sizeof( sayTextFmt[0] ); i++ )
			{
				size_t kl = strlen( sayTextFmt[i].key );
				if( strncasecmp( h, sayTextFmt[i].key, kl ) || isalnum( (unsigned char)h[kl] ) || h[kl] == '_' )
					continue;
				const char *val = sayTextFmt[i].value;
				snprintf( wrapBuf, sizeof( wrapBuf ), "%.*s%s%s", (int)( h - f ), f, val, h + kl );
				fmt_tran = wrapBuf;
				allowDead = sayTextFmt[i].allowDead;
				numArgs = sayTextFmt[i].numArgs;
				break;
			}
		}
	}

	// an unknown "#Token": the game's own strings (titles / resource), never the raw token
	static char locBuf[1024];
	if( !fmt_tran && fmt[0] == '#' )
	{
		const char *loc = CHudTextMessage::BufferedLocaliseTextString( fmt.Get() );
		if( loc && loc[0] && loc[0] != '#' )
		{
			strncpy( locBuf, loc, sizeof( locBuf ) - 1 );
			locBuf[sizeof( locBuf ) - 1] = 0;
			fmt_tran = locBuf;
			numArgs = argc;
			allowDead = true;
		}
	}

	// no translations
	if( !fmt_tran )
	{
		fmt_tran = fmt.Get();
		numArgs = argc;
		allowDead = true;
	}

	// If text is sent from dead player or spectator
	// don't draw it, until local player isn't specator or dead.
	if( !allowDead && !CL_IsDead() && !g_iUser1 )
	{
		return 1;
	}

	// Resolve missing nickname locally via client_index mapping.
	if( client_index > 0 && client_index <= MAX_PLAYERS && numArgs > 0 && argv[0].Length() == 0 )
	{
		GetPlayerInfo( client_index, &g_PlayerInfoList[client_index] );
		argv[0] = g_PlayerInfoList[client_index].name;
	}

	const char *args[3] = { argv[0].Get(), argv[1].Get(), argv[2].Get() };
	char tmp[1024];
	Localize_Format( tmp, sizeof( tmp ), fmt_tran, args, numArgs );

	SayTextPrint( tmp, strlen( tmp ), client_index );

	return 1;
}

// a letter cut in half is dropped: the server cuts a chat message at 127 bytes, which can fall inside
// a letter of 2-4 bytes (Cyrillic, Turkish, Chinese...), and the half showed as a wrong letter
static void DropBrokenLetters( char *s )
{
	unsigned char *in = (unsigned char *)s, *out = in;
	while( *in )
	{
		const unsigned char c = *in;
		int n = c < 0x80 ? 1 : ( c & 0xE0 ) == 0xC0 ? 2 : ( c & 0xF0 ) == 0xE0 ? 3 : ( c & 0xF8 ) == 0xF0 ? 4 : 0;
		int k = 1;
		while( k < n && ( in[k] & 0xC0 ) == 0x80 ) k++;
		if( n && k == n ) { memmove( out, in, n ); out += n; in += n; }
		else in += n ? k : 1; // a half letter or a stray byte
	}
	*out = 0;
}

void CHudSayText :: SayTextPrint( const char *pszBuf, int iBufSize, int clientIndex )
{
	char whole[1024];
	if( pszBuf )
	{
		strncpy( whole, pszBuf, sizeof( whole ) - 1 ); whole[sizeof( whole ) - 1] = 0;
		DropBrokenLetters( whole );
		pszBuf = whole;
		iBufSize = strlen( whole );
	}
	if ( m_HUD_saytext_console->value && pszBuf && *pszBuf )
	{
		// Print it straight to the console
		char szConsoleText[ MAX_CHARS_PER_LINE ];
		static cvar_t *con_chatcolors = gEngfuncs.pfnGetCvarPointer( "con_chatcolors" );
		if( con_chatcolors && con_chatcolors->value )
		{
			if( clientIndex > 0 && clientIndex <= MAX_PLAYERS ) GetPlayerInfo( clientIndex, &g_PlayerInfoList[clientIndex] );
			ColorSayTextForConsole( pszBuf, szConsoleText, sizeof( szConsoleText ) - 4, clientIndex );
		}
		else StripSayTextControlCodes( pszBuf, szConsoleText, sizeof( szConsoleText ) - 1 );

		// every message is a line of its own in the console: the messages of the plugins (client_print_color
		// and the like) come without a line end, and the next text of the console was glued to them
		const size_t len = strlen( szConsoleText );
		if( len > 0 && szConsoleText[len - 1] != '\n' )
		{
			szConsoleText[len] = '\n';
			szConsoleText[len + 1] = '\0';
		}
		ConsolePrint( szConsoleText );
	}

	// find an empty string slot
	int i;
	for ( i = 0; i < MAX_LINES; i++ )
	{
		if ( ! *g_szLineBuffer[i] )
			break;
	}
	if ( i == MAX_LINES )
	{
		// force scroll buffer up
		ScrollTextUp();
		i = MAX_LINES - 1;
	}

	g_iNameLengths[i] = 0;
	g_pflNameColors[i] = NULL;

#if 1
	// if it's a say message, search for the players name in the string
	if ( clientIndex > 0 && clientIndex <= MAX_PLAYERS )
	{
		GetPlayerInfo( clientIndex, &g_PlayerInfoList[clientIndex] );
		const char *pName = g_PlayerInfoList[clientIndex].name;
		g_pflNameColors[i] = GetClientColor( clientIndex );

		if ( pName )
		{
			const char *nameInString = strstr( pszBuf, pName );

			if ( nameInString )
			{
				g_iNameLengths[i] = strlen( pName ) + (nameInString - pszBuf);
			}
		}
	}
#endif


	strlcpy( g_szLineBuffer[i], pszBuf, sizeof( g_szLineBuffer[i] ) );

	// the line end of the message is not a line of the chat
    size_t n = strlen( g_szLineBuffer[i] );
    while( n > 0 && ( g_szLineBuffer[i][n - 1] == '\n' || g_szLineBuffer[i][n - 1] == '\r' ))
        g_szLineBuffer[i][--n] = 0;

	// make sure the text fits in one line
	EnsureTextFitsInOneLineAndWrapIfHaveTo( i );

	// Set scroll time
	if ( i == 0 )
	{
		flScrollTime = gHUD.m_flTime + m_HUD_saytext_time->value;
	}

	m_iFlags |= HUD_DRAW;
	if( m_HUD_saytext->value && m_HUD_saytext_sound && m_HUD_saytext_sound->value )
		PlaySound( "misc/talk.wav", 1 );

	if( !g_iUser1 )
	{
		Y_START = ScreenHeight - 60;
	}
	else
	{
		Y_START = ScreenHeight * 4 / 5;
	}
	Y_START -= (line_height * (MAX_LINES+1));

}

void CHudSayText :: EnsureTextFitsInOneLineAndWrapIfHaveTo( int line )
{
	ScopedSayTextFont font( m_HUD_saytext_fontsize, m_HUD_saytext_scale );	// wrapped at the size it is drawn
	int line_width = 0;
	DrawUtils::ConsoleStringSize(g_szLineBuffer[line], &line_width, &line_height );

	if ( (line_width + LINE_START) > MAX_LINE_WIDTH )
	{ // string is too long to fit on line
		// scan the string until we find what word is too long,  and wrap the end of the sentence after the word
		int length = LINE_START;
		int tmp_len = 0;
		char *last_break = NULL;
		for ( char *x = g_szLineBuffer[line]; *x != 0; x++ )
		{
			// check for a color change, if so skip past it
			if ( x[0] == '/' && x[1] == '(' )
			{
				x += 2;
				// skip forward until past mode specifier
				while ( *x != 0 && *x != ')' )
					x++;

				if ( *x != 0 )
					x++;

				if ( *x == 0 )
					break;
			}

			char buf[5];
			char *letter = x; // a whole UTF-8 letter: measured, and never cut, as one
			int n = 1;
			if ( (unsigned char)*x >= 0xC0 )
				while ( n < 4 && ( (unsigned char)x[n] & 0xC0 ) == 0x80 )
					n++;
			memcpy( buf, x, n );
			buf[n] = 0;
			x += n - 1;

			if ( *letter == ' ' && letter != g_szLineBuffer[line] )  // store each line break,  except for the very first character
				last_break = letter;

			DrawUtils::ConsoleStringSize( buf, &tmp_len, &line_height );
			length += tmp_len;

			if ( length > MAX_LINE_WIDTH )
			{  // needs to be broken up
				if ( !last_break )
					last_break = letter; // before this letter (one byte back could be inside the previous one)

				x = last_break;

				// find an empty string slot
				int j;
				do 
				{
					for ( j = 0; j < MAX_LINES; j++ )
					{
						if ( ! *g_szLineBuffer[j] )
							break;
					}
					if ( j == MAX_LINES )
					{
						// need to make more room to display text, scroll stuff up then fix the pointers
						int linesmoved = ScrollTextUp();
						line -= linesmoved;
						last_break = last_break - (sizeof(g_szLineBuffer[0]) * linesmoved);
					}
				}
				while ( j == MAX_LINES );

				// copy remaining string into next buffer,  making sure it starts with a space character
				if ( (char)*last_break == (char)' ' )
				{
					strlcat( g_szLineBuffer[j], last_break, sizeof( g_szLineBuffer[j] ) );
				}
				else
				{
					strlcat( g_szLineBuffer[j], " ", sizeof( g_szLineBuffer[j] ) );
					strlcat( g_szLineBuffer[j], last_break, sizeof( g_szLineBuffer[j] ) );
				}

				*last_break = 0; // cut off the last string

				EnsureTextFitsInOneLineAndWrapIfHaveTo( j );
				break;
			}
		}
	}
}


// the typing line under the chat lines (HUD units; the engine draws it, HUD_ChatInputPosition)
void SayText_InputPosition( int *x, int *y )
{
	int lh = line_height > 0 ? line_height : 16;
	*x = LINE_START;
	*y = ( g_iUser1 ? ScreenHeight * 4 / 5 : ScreenHeight - 60 ) - lh;
}
