/*
radar.h
Copyright (C) 2015 a1batross
*/
#pragma once
#ifndef RADAR_H
#define RADAR_H

class CClientSprite;

class CHudRadar: public CHudBase
{
public:
	virtual int Init();
	virtual int VidInit();
	virtual int Draw( float flTime );
	virtual void InitHUDData();
	virtual void Reset();
	virtual void Shutdown();

	int MsgFunc_Radar(const char *pszName,  int iSize, void *pbuf);

	void UserCmd_ShowRadar();
	void UserCmd_HideRadar();
	CClientSprite m_hRadar;
	CClientSprite m_hRadarOpaque;

	int MsgFunc_BombDrop(const char *pszName, int iSize, void *pbuf);
	int MsgFunc_BombPickup(const char *pszName, int iSize, void *pbuf);
	int MsgFunc_HostagePos(const char *pszName, int iSize, void *pbuf);
	int MsgFunc_HostageK(const char *pszName, int iSize, void *pbuf);
	int MsgFunc_Location(const char *pszName, int iSize, void *pbuf);

	void DrawMap( float flTime ); // radar_map.cpp
	void AddDeath( int victim, const Vector &pos ); // from DeathMsg, when the server sends it
private:

	cvar_t *cl_radartype;
	cvar_t *cl_radar_zoom;   // 1 like the original, 2 = half as far (dots twice as far apart)
	cvar_t *cl_radar_names;  // teammates' names at their dots
	cvar_t *cl_radar_deaths; // an X where a teammate fell, for some seconds
	cvar_t *cl_radar_map;    // 0 off, 1 overview picture (else walkable places), 2 walkable places
	cvar_t *cl_radar_map_alpha;
	cvar_t *cl_radar_health; // teammates' health under their dots (servers that send it)

	struct death_t { Vector pos; float until; } m_Deaths[33];

	int InitBuiltinTextures();
	void DrawPlayerLocation(int y);
	void DrawRadarDot(int x, int y, int r, int g, int b, int a);
	void DrawCross(int x, int y, int r, int g, int b, int a );

	// Call DrawT, DrawFlippedT or DrawRadarDot considering z value
	inline void DrawZAxis( Vector pos, int r, int g, int b, int a );

	void DrawT( int x, int y, int r, int g, int b, int a );
	void DrawFlippedT( int x, int y, int r, int g, int b, int a );
	bool HostageFlashTime( float flTime, struct hostage_info_t *pplayer );
	bool FlashTime( float flTime, struct extra_player_info_t *pplayer );
	Vector WorldToRadar(const Vector vPlayerOrigin, const Vector vObjectOrigin, const Vector vAngles );
	inline void DrawColoredTexture( int x, int y, int size, byte r, byte g, byte b, byte a, int texHandle );

public:
	bool bUseRenderAPI, bTexturesInitialized;
	int hCross, hT, hFlippedT;
	int iMaxRadius;
};

#endif // RADAR_H
