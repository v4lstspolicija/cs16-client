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
//  hud_update.cpp
//

#include <math.h>
#include "hud.h"
#include "cl_util.h"
#include <stdlib.h>
#include <memory.h>

int CL_ButtonBits( int );
void CL_ResetButtonBits( int bits );

extern float v_idlescale;
extern void HUD_SetCmdBits( int bits );

int CHud::UpdateClientData(client_data_t *cdata, float time)
{
	m_vecOrigin = cdata->origin;
	m_vecAngles = cdata->viewangles;

	m_iKeyBits = CL_ButtonBits( 0 );
	m_iWeaponBits = cdata->iWeaponBits;

	Think();

	// zoom_smooth: the AUG / SG 552 zoom eases in and out (seconds; 0 = at once, as original).
	// Sniper scopes stay instant (their black overlay snaps on)
	static cvar_t *zoom_smooth;
	static float s_fov, s_last;
	if( !zoom_smooth )
		zoom_smooth = CVAR_CREATE( "zoom_smooth", "0", FCVAR_ARCHIVE );
	float target = (float)m_iFOV, dt = time - s_last;
	s_last = time;
	if( zoom_smooth->value <= 0.0f || target <= 40.0f || s_fov <= 40.0f || dt <= 0.0f || dt > 0.5f || !s_fov )
		s_fov = target;
	else
	{
		s_fov += ( target - s_fov ) * min( 1.0f, dt / max( 0.01f, zoom_smooth->value * 0.3f ));
		if( fabs( s_fov - target ) < 0.05f ) s_fov = target;
	}
	cdata->fov = s_fov;
	
	v_idlescale = m_iConcussionEffect;

	CL_ResetButtonBits( m_iKeyBits );

	// return 1 if in anything in the client_data struct has been changed, 0 otherwise
	return 1;
}


