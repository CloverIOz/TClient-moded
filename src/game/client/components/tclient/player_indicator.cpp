#include "player_indicator.h"

#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/animstate.h>
#include <game/client/gameclient.h>
#include <game/client/render.h>

void CPlayerIndicator::OnRender()
{
	if(!g_Config.m_TcPlayerIndicator || !g_Config.m_TcIndicatorOpacity)
		return;

	// Don't render if we can't find our own tee
	if(GameClient()->m_Snap.m_LocalClientId == -1 || !GameClient()->m_Snap.m_aCharacters[GameClient()->m_Snap.m_LocalClientId].m_Active)
		return;

	// Don't render if not race gamemode or in demo
	if(!GameClient()->m_GameInfo.m_Race || Client()->State() == IClient::STATE_DEMOPLAYBACK || !GameClient()->m_Camera.ZoomAllowed())
		return;

	const vec2 Position = GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_RenderPos;
	const CScreenRect ScreenRect = Graphics()->GetScreen();

	Graphics()->TextureClear();
	ColorRGBA Col = ColorRGBA(0.0f, 0.0f, 0.0f, 1.0f);
	if(!(GameClient()->m_Teams.Team(GameClient()->m_Snap.m_LocalClientId) == 0 && g_Config.m_TcIndicatorTeamOnly))
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!GameClient()->m_Snap.m_apPlayerInfos[i] || i == GameClient()->m_Snap.m_LocalClientId)
				continue;

			const auto &OtherTee = GameClient()->m_aClients[i];
			if(
				OtherTee.m_Team == GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_Team &&
				!OtherTee.m_Spec &&
				GameClient()->m_Snap.m_aCharacters[i].m_Active)
			{
				if(g_Config.m_TcPlayerIndicatorFreeze && !(OtherTee.m_FreezeEnd > 0 || OtherTee.m_DeepFrozen))
					continue;

				// Hide tees on our screen if the config is set to do so
				if(g_Config.m_TcIndicatorHideVisible && ScreenRect.Inside(OtherTee.m_RenderPos))
					continue;

				const vec2 Delta = OtherTee.m_RenderPos - Position;
				const float Distance = length(Delta);
				const vec2 Norm = Distance > 0 ? Delta / Distance : vec2(0, 0);

				float Offset = g_Config.m_TcIndicatorOffset;
				if(g_Config.m_TcIndicatorVariableDistance)
				{
					Offset = mix((float)g_Config.m_TcIndicatorOffset, (float)g_Config.m_TcIndicatorOffsetMax,
						std::min(Distance / g_Config.m_TcIndicatorMaxDistance, 1.0f));
				}

				vec2 IndicatorPos(Norm.x * Offset + Position.x, Norm.y * Offset + Position.y);
				const bool Frozen = OtherTee.m_FreezeEnd > 0 || OtherTee.m_DeepFrozen;
				float Alpha = g_Config.m_TcIndicatorOpacity / 100.0f;
				if(Frozen)
				{
					// check if player is frozen or is getting saved
					if(OtherTee.m_Predicted.m_IsInFreeze == 0)
					{
						// player is on the way to get free again
						Col = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcIndicatorSaved));
					}
					else
					{
						// player is frozen
						Col = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcIndicatorFreeze));
					}
					if(g_Config.m_TcIndicatorTees)
						Alpha *= 0.8f;
				}
				else
				{
					Col = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_TcIndicatorAlive));
				}
				bool HideIfNotWar = false;
				ColorRGBA PrevCol = Col;
				if(g_Config.m_TcWarListIndicator)
				{
					HideIfNotWar = true;
					if(g_Config.m_TcWarListIndicatorAll)
					{
						if(GameClient()->m_WarList.GetAnyWar(i))
						{
							Col = GameClient()->m_WarList.GetPriorityColor(i);
							HideIfNotWar = false;
						}
					}
					if(g_Config.m_TcWarListIndicatorTeam)
					{
						if(GameClient()->m_WarList.GetWarData(i).m_WarGroupMatches[2])
						{
							Col = GameClient()->m_WarList.m_WarTypes[2]->m_Color;
							HideIfNotWar = false;
						}
					}
					if(g_Config.m_TcWarListIndicatorEnemy)
					{
						if(GameClient()->m_WarList.GetWarData(i).m_WarGroupMatches[1])
						{
							Col = GameClient()->m_WarList.m_WarTypes[1]->m_Color;
							HideIfNotWar = false;
						}
					}
				}

				if(HideIfNotWar)
					continue;
				if(!g_Config.m_TcWarListIndicatorColors)
					Col = PrevCol;

				Col.a = Alpha;

				if(g_Config.m_TcIndicatorTees)
				{
					CTeeRenderInfo TeeInfo = OtherTee.m_RenderInfo;
					TeeInfo.m_Size = g_Config.m_TcIndicatorRadius * 4.0f;
					if(Frozen)
					{
						TeeInfo.m_ColorBody.r *= 0.4f;
						TeeInfo.m_ColorBody.g *= 0.4f;
						TeeInfo.m_ColorBody.b *= 0.4f;
						TeeInfo.m_ColorFeet.r *= 0.4f;
						TeeInfo.m_ColorFeet.g *= 0.4f;
						TeeInfo.m_ColorFeet.b *= 0.4f;
					}
					RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, OtherTee.m_RenderCur.m_Emote, vec2(1.0f, 0.0f), IndicatorPos, Col.a);
				}
				else
				{
					Graphics()->QuadsBegin();
					Graphics()->SetColor(Col);
					Graphics()->DrawCircle(IndicatorPos.x, IndicatorPos.y, g_Config.m_TcIndicatorRadius, 16);
					Graphics()->QuadsEnd();
				}
			}
		}
	}

	// reset texture color
	Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
}
