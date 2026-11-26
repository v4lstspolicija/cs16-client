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
// menu.cpp
//
// generic menu handler
//
#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "com_weapons.h"

#include <string.h>
#include <stdio.h>
#include "draw_util.h"
#include "strl.h"

//#include "vgui_TeamFortressViewport.h"

#define MAX_MENU_STRING	512

char g_szMenuString[MAX_MENU_STRING];
char g_szPrelocalisedMenuString[MAX_MENU_STRING];

int KB_ConvertString( char *in, char **ppout );

void Touch_CloseMenu()
{
	gMobileAPI.pfnTouchRemoveButton( "_menu_*" );
	gMobileAPI.pfnTouchSetClientOnly( 0 );
}

int CHudMenu :: Init( void )
{
	gHUD.AddHudElem( this );

	HOOK_MESSAGE( gHUD.m_Menu, ShowMenu );
	HOOK_MESSAGE( gHUD.m_Menu, VGUIMenu );
	HOOK_MESSAGE( gHUD.m_Menu, BuyClose );
	HOOK_MESSAGE( gHUD.m_Menu, AllowSpec );
	HOOK_COMMAND( gHUD.m_Menu, "client_buy_open", OldStyleMenuOpen );
	HOOK_COMMAND( gHUD.m_Menu, "client_buy_close", OldStyleMenuClose );
	HOOK_COMMAND( gHUD.m_Menu, "showvguimenu", ShowVGUIMenu );
	HOOK_COMMAND( gHUD.m_Menu, "+commandmenu", CommandMenuDown );
	HOOK_COMMAND( gHUD.m_Menu, "-commandmenu", CommandMenuUp );
	m_iCmdMenu = -1;

	_extended_menus = CVAR_CREATE("_extended_menus", "1", FCVAR_ARCHIVE);

	InitHUDData();

	m_bAllowSpec = true; // by default, spectating is allowed

	return 1;
}

void CHudMenu :: InitHUDData( void )
{
	m_fMenuDisplayed = 0;
	m_bitsValidSlots = 0;
	Reset();
}

void CHudMenu :: Reset( void )
{
	g_szPrelocalisedMenuString[0] = 0;
	m_fWaitingForMore = FALSE;
}

int CHudMenu :: VidInit( void )
{
	return 1;
}

int CHudMenu :: Draw( float flTime )
{
	// check for if menu is set to disappear
	if ( m_flShutoffTime > 0 )
	{
		if ( m_flShutoffTime <= gHUD.m_flTime )
		{  // times up, shutoff
			UserCmd_OldStyleMenuClose();
			return 1;
		}
	}

	// don't draw the menu if the scoreboard is being shown
	//if ( gViewPort && gViewPort->IsScoreBoardVisible() )
		//return 1;

	// draw the menu, along the left-hand side of the screen

	// count the number of newlines
	int nlc = 0;
	int i;
	for ( i = 0; i < MAX_MENU_STRING && g_szMenuString[i] != '\0'; i++ )
	{
		if ( g_szMenuString[i] == '\n' )
			nlc++;
	}

	// center it
	const int lineGap = max( 24, gHUD.GetCharHeight() + 6 ); // follows the HUD font size
	int y = (ScreenHeight/2) - ((nlc/2)*lineGap/2) - 40; // make sure it is above the say text
	const int margin = 20;
	int x = margin;

	i = 0;
	while ( i < MAX_MENU_STRING && g_szMenuString[i] != '\0' )
	{
		DrawUtils::DrawHudString( x, y, ScreenWidth - margin, g_szMenuString + i, 255, 255, 255 );
		y += lineGap;

		while ( i < MAX_MENU_STRING && g_szMenuString[i] != '\0' && g_szMenuString[i] != '\n' )
			i++;
		if ( g_szMenuString[i] == '\n' )
			i++;
	}

	return 1;
}

// selects an item from the menu
void CHudMenu :: SelectMenuItem( int menu_item )
{
	if( m_iCmdMenu >= 0 && CommandMenuSelect( menu_item ))
		return;

	// if menu_item is in a valid slot,  send a menuselect command to the server
	if ( (menu_item > 0) && (m_bitsValidSlots & (1 << (menu_item-1))) )
	{
		char szbuf[32];
		sprintf( szbuf, "menuselect %d\n", menu_item );
		ClientCmd( szbuf );

		UserCmd_OldStyleMenuClose();
	}
}


// Message handler for ShowMenu message
// takes four values:
//		short: a bitfield of keys that are valid input
//		char : the duration, in seconds, the menu should stay up. -1 means is stays until something is chosen.
//		byte : a boolean, TRUE if there is more string yet to be received before displaying the menu, FALSE if it's the last string
//		string: menu string to display
// if this message is never received, then scores will simply be the combined totals of the players.
int CHudMenu :: MsgFunc_ShowMenu( const char *pszName, int iSize, void *pbuf )
{
	char *temp = NULL, *menustring;

	BufferReader reader( pszName, pbuf, iSize );

	m_bitsValidSlots = reader.ReadShort();
	int DisplayTime = reader.ReadChar();
	int NeedMore = reader.ReadByte();

	if ( DisplayTime > 0 )
		m_flShutoffTime = DisplayTime + gHUD.m_flTime;
	else
		m_flShutoffTime = -1;

	if ( !m_bitsValidSlots )
	{
		UserCmd_OldStyleMenuClose(); // no valid slots means that the menu should be turned off
		return 1;
	}

	menustring = reader.ReadString();
	m_iCmdMenu = -1;

	// menu will be replaced by scripted touch config
	// so execute it and exit
	// touch screens only: on a Mac the touch radio menus (touch/radio*.cfg) drew nothing,
	// Z / X / C opened an invisible menu. Here the radio menu is the normal text menu.
#ifdef __ANDROID__
	const bool touchMenus = _extended_menus->value != 0.0f;
#else
	const bool touchMenus = false;
#endif
	if( touchMenus )
	{
		if( !strncmp(menustring, "#Radio", 6 ) )
		{
			if( menustring[6] == 'A' )
			{
				ShowVGUIMenu(MENU_RADIOA); return 1;
			}
			else if( menustring[6] == 'B' )
			{
				ShowVGUIMenu(MENU_RADIOB); return 1;
			}
			else if( menustring[6] == 'C' )
			{
				ShowVGUIMenu(MENU_RADIOC); return 1;
			}
			else ShowVGUIMenu( MENU_NUMERICAL_MENU ); // we just show touch screen numbers
		}
		else ShowVGUIMenu(MENU_NUMERICAL_MENU);
	}
	else ShowVGUIMenu(MENU_NUMERICAL_MENU);

	if ( !m_fWaitingForMore ) // this is the start of a new menu
	{
		strlcpy( g_szPrelocalisedMenuString, menustring, sizeof( g_szPrelocalisedMenuString ) );
	}
	else
	{  // append to the current menu string
		strlcat( g_szPrelocalisedMenuString, menustring, sizeof( g_szPrelocalisedMenuString ) );
	}

	if ( !NeedMore )
	{  // we have the whole string, so we can localise it now
		strlcpy( g_szMenuString, gHUD.m_TextMessage.BufferedLocaliseTextString( g_szPrelocalisedMenuString ), sizeof( g_szMenuString ) );
		// Swap in characters
		if ( KB_ConvertString( g_szMenuString, &temp ) )
		{
			strlcpy( g_szMenuString, temp, sizeof( g_szMenuString ) );
			free( temp );
		}
	}

	m_fMenuDisplayed = 1;
	m_iFlags |= HUD_DRAW;

	m_fWaitingForMore = NeedMore;

	return 1;
}

int CHudMenu::MsgFunc_VGUIMenu( const char *pszName, int iSize, void *pbuf )
{
	BufferReader reader( pszName, pbuf, iSize );

	int menuType = reader.ReadByte();
	m_bitsValidSlots = reader.ReadShort(); // is ignored

	ShowVGUIMenu(menuType);
	return 1;
}

int CHudMenu::MsgFunc_BuyClose(const char *pszName, int iSize, void *pbuf)
{
	Touch_CloseMenu();

	if (g_pMenu)
		g_pMenu->HideVGUIMenu();

	return 1;
}

int CHudMenu::MsgFunc_AllowSpec(const char *pszName, int iSize, void *pbuf)
{
	BufferReader reader( pszName, pbuf, iSize );

	m_bAllowSpec = (bool)reader.ReadByte();

	return 1;
}

void CHudMenu::UserCmd_OldStyleMenuOpen()
{
	m_flShutoffTime = -1; // stay open until user will not close it
	strlcpy( g_szMenuString, gHUD.m_TextMessage.BufferedLocaliseTextString("Buy"), sizeof( g_szMenuString ) );
}

void CHudMenu::UserCmd_OldStyleMenuClose()
{
	m_iCmdMenu = -1;
	m_fMenuDisplayed = 0; // no valid slots means that the menu should be turned off
	m_iFlags &= ~HUD_DRAW;

	Touch_CloseMenu();
}

// lol, no real VGUI here
// it's really good only for touchscreen

void CHudMenu::ShowVGUIMenu( int menuType )
{
	int team = g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber;
	int haveCancel = team != TEAM_UNASSIGNED ? 1 : 0;

	if( g_pMenu && !UseOldTouchMenusEnabled() )
	{
		switch( menuType )
		{
		case MENU_TEAM:
		{
			int param = 0;
			if( m_bAllowSpec )
			{
				if( g_iTeamNumber == TEAM_UNASSIGNED ||
					g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].dead ||
					!g_iFreezeTimeOver )
				{
					param |= 1 << 0;
				}
			}

			if( IsASMapType() && g_iTeamNumber == TEAM_CT )
				param |= 1 << 1;

			if( haveCancel )
				param |= 1 << 2;

			g_pMenu->ShowVGUIMenu( menuType, param, 0 );
			return;
		}
		case MENU_CLASS_T:
		case MENU_CLASS_CT:
			g_pMenu->ShowVGUIMenu( menuType, gHUD.GetGameType() == GAME_CZERO, haveCancel );
			return;
		case MENU_BUY:
		case MENU_BUY_PISTOL:
		case MENU_BUY_SHOTGUN:
		case MENU_BUY_RIFLE:
		case MENU_BUY_SUBMACHINEGUN:
		case MENU_BUY_MACHINEGUN:
		case MENU_BUY_ITEM:
			g_pMenu->ShowVGUIMenu( menuType, gHUD.GetGameType() == GAME_CZERO, team );
			return;
		}
	}

	const char *szCmd;

	switch(menuType)
	{
	case MENU_TEAM:
		szCmd = "exec touch/chooseteam.cfg";
		break;
	case MENU_CLASS_T:
		szCmd = "exec touch/chooseteam_tr.cfg";
		break;
	case MENU_CLASS_CT:
		szCmd = "exec touch/chooseteam_ct.cfg";
		break;
	case MENU_BUY:
		szCmd = "exec touch/buy.cfg";
		break;
	case MENU_BUY_PISTOL:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_pistol_t.cfg";
		else szCmd = "exec touch/buy_pistol_ct.cfg";
		break;
	case MENU_BUY_SHOTGUN:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_shotgun_t.cfg";
		else szCmd = "exec touch/buy_shotgun_ct.cfg";
		break;
	case MENU_BUY_RIFLE:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_rifle_t.cfg";
		else szCmd ="exec touch/buy_rifle_ct.cfg";
		break;
	case MENU_BUY_SUBMACHINEGUN:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_submachinegun_t.cfg";
		else szCmd = "exec touch/buy_submachinegun_ct.cfg";
		break;
	case MENU_BUY_MACHINEGUN:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_machinegun_t.cfg";
		else szCmd = "exec touch/buy_machinegun_ct.cfg";
		break;
	case MENU_BUY_ITEM:
		if( g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber == TEAM_TERRORIST )
			szCmd = "exec touch/buy_item_t.cfg";
		else szCmd = "exec touch/buy_item_ct.cfg";
		break;
	case MENU_RADIOA:
		szCmd = "exec touch/radioa.cfg";
		break;
	case MENU_RADIOB:
		szCmd = "exec touch/radiob.cfg";
		break;
	case MENU_RADIOC:
		szCmd = "exec touch/radioc.cfg";
		break;
	case MENU_RADIOSELECTOR:
		szCmd = "exec touch/radioselector.cfg";
		break;
	case MENU_BUY_CSDM:
		szCmd = "exec touch/custom/dm_menu.cfg";
		break;
	case MENU_NUMERICAL_MENU:
#ifdef __ANDROID__
		szCmd = "exec touch/numerical_menu.cfg";
		break;
#else
		return;
#endif
	default:
		UserCmd_OldStyleMenuClose();
		return;
	}

	m_fMenuDisplayed = 1;
	ClientCmd(szCmd);
}

void CHudMenu::UserCmd_ShowVGUIMenu()
{
	if( gEngfuncs.Cmd_Argc() < 2 )
	{
		ConsolePrint("usage: showvguimenu <menuType>\n");
		return;
	}

	int menuType = atoi(gEngfuncs.Cmd_Argv(1));
	ShowVGUIMenu(menuType);
}


// ---------------------------------------------------------------------
// Command menu (H: +commandmenu), from commandmenu.txt like the Windows game's, shown as a
// numbered menu like the radio menus: number keys pick, 0 goes back / closes, H again closes.

#include "vgui_parser.h"

struct cmdnode_t
{
	char key[4];
	char label[96];
	char cmd[192];
	int parent;
};
static cmdnode_t s_cmdNodes[512];
static int s_cmdCount;

static const char *CmdMenu_MapName( char *buf, size_t size )
{
	const char *level = gEngfuncs.pfnGetLevelName();
	const char *s = level ? strrchr( level, '/' ) : NULL;
	strlcpy( buf, s ? s + 1 : ( level ? level : "" ), size );
	char *dot = strrchr( buf, '.' );
	if( dot ) *dot = 0;
	return buf;
}

// items until '}' (or the end): [CUSTOM] [MAP name] [TEAM1-4] [TOGGLE] "key" "label" ( "command" | { ... } )
static char *CmdMenu_Parse( char *p, int parent, const char *map, int team, bool keep )
{
	char token[1024];
	while(( p = gEngfuncs.COM_ParseFile( p, token )))
	{
		if( !strcmp( token, "}" ))
			return p;
		bool use = keep;
		for( ;; )
		{
			if( !strcmp( token, "CUSTOM" ) || !strcmp( token, "TOGGLE" ))
				;
			else if( !strcmp( token, "MAP" ))
			{
				if( !( p = gEngfuncs.COM_ParseFile( p, token ))) return NULL;
				if( stricmp( token, map )) use = false;
			}
			else if( !strncmp( token, "TEAM", 4 ) && token[4] >= '1' && token[4] <= '4' && !token[5] )
			{
				if( team != token[4] - '0' ) use = false;
			}
			else break;
			if( !( p = gEngfuncs.COM_ParseFile( p, token ))) return NULL;
		}
		cmdnode_t node = {};
		strlcpy( node.key, token, sizeof( node.key ));
		if( !( p = gEngfuncs.COM_ParseFile( p, token ))) return NULL;
		const char *label = token[0] == '#' ? Localize( token ) : token;
		strlcpy( node.label, label ? label : token, sizeof( node.label ));
		node.parent = parent;
		if( !( p = gEngfuncs.COM_ParseFile( p, token ))) return NULL;
		int self = -1;
		if( use && s_cmdCount < (int)( sizeof( s_cmdNodes ) / sizeof( s_cmdNodes[0] )))
		{
			self = s_cmdCount;
			s_cmdNodes[s_cmdCount++] = node;
		}
		if( !strcmp( token, "{" ))
			p = CmdMenu_Parse( p, self, map, team, use && self >= 0 );
		else if( self >= 0 )
			strlcpy( s_cmdNodes[self].cmd, token, sizeof( s_cmdNodes[self].cmd ));
		if( !p ) return NULL;
	}
	return NULL;
}

static bool CmdMenu_Load( void )
{
	char *file = (char *)gEngfuncs.COM_LoadFile( "commandmenu.txt", 5, NULL );
	if( !file )
		return false;
	char map[64];
	CmdMenu_MapName( map, sizeof( map ));
	s_cmdCount = 0;
	CmdMenu_Parse( file, -1, map, g_PlayerExtraInfo[gHUD.m_Scoreboard.m_iPlayerNum].teamnumber, true );
	gEngfuncs.COM_FreeFile( file );
	return s_cmdCount > 0;
}

static int CmdMenu_KeyNum( const char *key )
{
	if( key[0] >= '1' && key[0] <= '9' && !key[1] ) return key[0] - '0';
	if( key[0] == '0' && !key[1] ) return 10;
	return 0;
}

void CHudMenu::CommandMenuShow( int node )
{
	char *out = g_szMenuString;
	size_t left = sizeof( g_szMenuString );
	int n = snprintf( out, left, "%s\n\n", node >= 0 ? s_cmdNodes[node].label : "Command Menu" );
	out += n; left -= n;

	m_bitsValidSlots = 0;
	for( int i = 0; i < s_cmdCount && left > 1; i++ )
	{
		if( s_cmdNodes[i].parent != node )
			continue;
		int k = CmdMenu_KeyNum( s_cmdNodes[i].key );
		if( !k )
			continue;
		bool sub = !s_cmdNodes[i].cmd[0];
		n = snprintf( out, left, "%s. %s%s\n", s_cmdNodes[i].key, s_cmdNodes[i].label, sub ? "  >" : "" );
		out += n; left -= n;
		m_bitsValidSlots |= 1 << ( k - 1 );
	}
	if( !( m_bitsValidSlots & ( 1 << 9 )) && left > 1 )
	{
		snprintf( out, left, "\n0. %s", node >= 0 ? "Back" : "Close" );
		m_bitsValidSlots |= 1 << 9;
	}

	m_iCmdMenu = node < 0 ? s_cmdCount : node; // s_cmdCount: the top level
	m_flShutoffTime = -1;
	m_fWaitingForMore = 0;
	m_fMenuDisplayed = 1;
	m_iFlags |= HUD_DRAW;
}

bool CHudMenu::CommandMenuSelect( int item )
{
	int node = m_iCmdMenu >= s_cmdCount ? -1 : m_iCmdMenu;
	for( int i = 0; i < s_cmdCount; i++ )
	{
		if( s_cmdNodes[i].parent != node || CmdMenu_KeyNum( s_cmdNodes[i].key ) != item )
			continue;
		if( !s_cmdNodes[i].cmd[0] )
		{
			CommandMenuShow( i ); // a submenu
			return true;
		}
		char cmd[256];
		strlcpy( cmd, s_cmdNodes[i].cmd, sizeof( cmd ));
		UserCmd_OldStyleMenuClose();
		if( !strcmp( cmd, "!MAPBRIEFING" ))
		{
			// the map's description (maps/<map>.txt) in the menu
			char map[64], path[96];
			CmdMenu_MapName( map, sizeof( map ));
			snprintf( path, sizeof( path ), "maps/%s.txt", map );
			char *text = (char *)gEngfuncs.COM_LoadFile( path, 5, NULL );
			snprintf( g_szMenuString, sizeof( g_szMenuString ), "%s\n\n%s\n\n0. Close", map,
				text ? text : "This map has no description." );
			if( text ) gEngfuncs.COM_FreeFile( text );
			m_bitsValidSlots = 1 << 9;
			m_iCmdMenu = s_cmdCount; // 0 closes it
			m_flShutoffTime = -1;
			m_fMenuDisplayed = 1;
			m_iFlags |= HUD_DRAW;
			return true;
		}
		strlcat( cmd, "\n", sizeof( cmd ));
		ClientCmd( cmd );
		return true;
	}
	if( item == 10 )
	{
		// 0: back one level, or close at the top
		if( node >= 0 )
			CommandMenuShow( s_cmdNodes[node].parent );
		else
			UserCmd_OldStyleMenuClose();
		return true;
	}
	return true; // a number not in this menu: nothing
}

void CHudMenu::UserCmd_CommandMenuDown( void )
{
	// H opens it, H again closes it (Windows: the menu stays while you pick)
	if( m_iCmdMenu >= 0 && m_fMenuDisplayed )
	{
		UserCmd_OldStyleMenuClose();
		return;
	}
	if( !CmdMenu_Load( ))
		return;
	CommandMenuShow( -1 );
}

void CHudMenu::UserCmd_CommandMenuUp( void )
{
}
