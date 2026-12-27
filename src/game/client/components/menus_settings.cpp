/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/math.h>
#include <base/str.h>

#include <engine/graphics.h>
#include <engine/font_icons.h>
#include <engine/textrender.h>
#include <game/client/animstate.h>
#include <game/client/skin.h>
#include <engine/shared/config.h>

#include <game/client/components/menu_background.h>
#include <game/client/components/tooltips.h>
#include <game/client/gameclient.h>
#include <game/client/moded.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>

void CMenus::SetNeedSendInfo()
{
	if(m_Dummy)
		m_NeedSendDummyinfo = true;
	else
		m_NeedSendinfo = true;
}

void CMenus::RenderSettings(CUIRect MainView)
{
	// render background
	CUIRect Button, TabBar, RestartBar;
	const bool BetterTabs = g_Config.m_BcMenuUiStyle && g_Config.m_BcMenuUiNewTabOption;
	const bool Left = BetterTabs && !g_Config.m_BcMenuUiTabSide;
	if(Left)
		MainView.VSplitLeft(120.0f, &TabBar, &MainView);
	else
		MainView.VSplitRight(120.0f, &MainView, &TabBar);
	MainView.Draw(ms_ColorTabbarActive, IGraphics::CORNER_B, 10.0f);
	MainView.Margin(20.0f, &MainView);

	const bool NeedRestart = m_NeedRestartGraphics || m_NeedRestartSound || m_NeedRestartUpdate;
	if(NeedRestart)
	{
		MainView.HSplitBottom(20.0f, &MainView, &RestartBar);
		MainView.HSplitBottom(10.0f, &MainView, nullptr);
	}

	TabBar.HSplitTop(18.0f, &Button, &TabBar);
	Button.Draw(ms_ColorTabbarActive, Left ? IGraphics::CORNER_BL : IGraphics::CORNER_BR, 10.0f);

	struct SSettingsTab
	{
		int m_Id;
		const char *m_pLabel;
	};
	const SSettingsTab aTabs[] = {
		{SETTINGS_LANGUAGE, Localize("Language")},
		{SETTINGS_GENERAL, Localize("General")},
		{SETTINGS_PLAYER, Localize("Player")},
		{SETTINGS_TEE, Client()->IsSixup() ? "Tee 0.7" : Localize("Tee")},
		{SETTINGS_APPEARANCE, Localize("Appearance")},
		{SETTINGS_CONTROLS, Localize("Controls")},
		{SETTINGS_GRAPHICS, Localize("Graphics")},
		{SETTINGS_SOUND, Localize("Sound")},
		{SETTINGS_DDNET, Localize("DDNet")},
		{SETTINGS_ASSETS, Localize("Assets")},
		{SETTINGS_TCLIENT, TCLocalize("TClient")},
		{SETTINGS_MODED_TOGGLE, "TClientModed"},
		{SETTINGS_MODED_VISUAL, "Визуал"},
		{SETTINGS_MODED_GAMEPLAY, "Геймплей"},
		{SETTINGS_MODED_OTHER, "Другое"},
		{SETTINGS_BEST_TOGGLE, "BestClient"},
		{SETTINGS_BEST_VISUAL, "Визуал"},
		{SETTINGS_BEST_GAMEPLAY, "Геймплей"},
		{SETTINGS_BEST_OTHER, "Другое"},
		{SETTINGS_PROFILES, Localize("Profiles")},
		{SETTINGS_CONFIGS, Localize("Configs")},
		{SETTINGS_CREDITS, Localize("Credits")}};
	static CButtonContainer s_aTabButtons[SETTINGS_LENGTH];
	const auto IsModedPage = [](int Page) {
		return Page >= SETTINGS_MODED_VISUAL && Page <= SETTINGS_MODED_OTHER;
	};

	const auto IsBestPage = [](int Page) {
		return Page >= SETTINGS_BEST_VISUAL && Page <= SETTINGS_BEST_OTHER;
	};
	static bool s_Restored = false;
	if(!s_Restored)
	{
		m_BestExpanded = IsBestPage(g_Config.m_UiSettingsPage);
		m_ModedExpanded = IsModedPage(g_Config.m_UiSettingsPage);
		s_Restored = true;
	}

	const float RowHeight = std::min(30.0f, TabBar.h / std::size(aTabs));
	const float Step = Client()->RenderFrameTime() / 0.22f;
	auto Slide = [&](bool Expanded, float &Progress) {
		Progress = std::clamp(Progress + (Expanded ? Step : -Step), 0.0f, 1.0f);
		return Progress * Progress * (3.0f - 2.0f * Progress);
	};
	const float ModedSlide = Slide(m_ModedExpanded, m_ModedExpandProgress);
	const float BestSlide = Slide(m_BestExpanded, m_BestExpandProgress);
	CUIRect SubTabs;
	for(const auto &Tab : aTabs)
	{
		const int Id = Tab.m_Id;
		const bool SubTab = IsModedPage(Id) || IsBestPage(Id);
		const float Progress = IsBestPage(Id) ? BestSlide : ModedSlide;
		if(SubTab && Progress <= 0.0f)
			continue;
		if(Id == SETTINGS_MODED_VISUAL || Id == SETTINGS_BEST_VISUAL)
		{
			const float FullHeight = RowHeight * 3;
			CUIRect Visible;
			TabBar.HSplitTop(FullHeight * Progress, &Visible, &TabBar);
			SubTabs = Visible;
			SubTabs.y -= FullHeight - Visible.h;
			SubTabs.h = FullHeight;
			Visible.w += m_aAnimatorsSettingsTab[Id].m_WOffset;
			Ui()->ClipEnable(&Visible);
		}
		CUIRect &Rows = SubTab ? SubTabs : TabBar;
		Rows.HSplitTop(RowHeight, &Button, &Rows);
		Button.HMargin(1.8f, &Button);
		if(SubTab)
			Button.VSplitLeft(12.0f, nullptr, &Button);
		if(BetterTabs)
			Button.VMargin(3.0f, &Button);

		const bool Selected = Id == SETTINGS_MODED_TOGGLE ? !m_ModedExpanded && IsModedPage(g_Config.m_UiSettingsPage) :
			Id == SETTINGS_BEST_TOGGLE ? !m_BestExpanded && IsBestPage(g_Config.m_UiSettingsPage) : g_Config.m_UiSettingsPage == Id;
		const int Corners = SubTab || BetterTabs ? IGraphics::CORNER_ALL : IGraphics::CORNER_R;
		if(DoButton_MenuTab(&s_aTabButtons[Id], Tab.m_pLabel, Selected, &Button, Corners, &m_aAnimatorsSettingsTab[Id]))
		{
			if(Id == SETTINGS_MODED_TOGGLE)
				m_ModedExpanded = !m_ModedExpanded;
			else if(Id == SETTINGS_BEST_TOGGLE)
				m_BestExpanded = !m_BestExpanded;
			else
				g_Config.m_UiSettingsPage = Id;
		}
		if(Id == SETTINGS_MODED_OTHER || Id == SETTINGS_BEST_OTHER)
			Ui()->ClipDisable();
	}

	static int s_LastPage = -1;
	static int64_t s_Start = 0;
	if(g_Config.m_TcAnimations && g_Config.m_TcAnimSettings)
		MainView.x += 16.0f * Moded::Reveal(s_LastPage, g_Config.m_UiSettingsPage, s_Start, g_Config.m_TcAnimSettingsMs);

	if(g_Config.m_UiSettingsPage == SETTINGS_LANGUAGE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		RenderLanguageSettings(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_GENERAL)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GENERAL);
		RenderSettingsGeneral(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_PLAYER)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_PLAYER);
		RenderSettingsPlayer(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_TEE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_TEE);
		if(Client()->IsSixup())
			RenderSettingsTee7(MainView);
		else
			RenderSettingsTee(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_APPEARANCE)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_APPEARANCE);
		RenderSettingsAppearance(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CONTROLS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_CONTROLS);
		m_MenusSettingsControls.Render(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_GRAPHICS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GRAPHICS);
		RenderSettingsGraphics(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_SOUND)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_SOUND);
		RenderSettingsSound(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_DDNET)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_DDNET);
		RenderSettingsDDNet(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_ASSETS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_ASSETS);
		RenderSettingsAssets(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_TCLIENT) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		RenderSettingsTClient(MainView);
	}
	else if(IsBestPage(g_Config.m_UiSettingsPage))
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		RenderBestClient(MainView);
	}
	else if(IsModedPage(g_Config.m_UiSettingsPage))
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_LANGUAGE);
		if(g_Config.m_UiSettingsPage == SETTINGS_MODED_OTHER)
		{
			MainView.HSplitTop(30.0f, &Button, &MainView);
			Ui()->DoLabel(&Button, "Другое", 20.0f, TEXTALIGN_ML);
			MainView.HSplitTop(20.0f, &Button, &MainView);
			if(DoButton_CheckBox(&g_Config.m_TcSessionChat, "История чата за сессию (4096 сообщений)", g_Config.m_TcSessionChat, &Button))
				g_Config.m_TcSessionChat ^= 1;
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcSessionChat, &Button, "Откройте чат и крутите колесо вверх. При отключении останутся последние 64 сообщения. История очищается при новом подключении.", 270.0f);
		}
		else if(g_Config.m_UiSettingsPage == SETTINGS_MODED_VISUAL)
		{
			MainView.HSplitTop(30.0f, &Button, &MainView);
			Ui()->DoLabel(&Button, "Визуал", 20.0f, TEXTALIGN_ML);
			MainView.HSplitTop(5.0f, nullptr, &MainView);
			MainView.HSplitTop(20.0f, &Button, &MainView);
			if(DoButton_CheckBox(&g_Config.m_TcReverseLook, "Разворот взгляда на 180°", g_Config.m_TcReverseLook, &Button))
				g_Config.m_TcReverseLook ^= 1;
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcReverseLook, &Button, "Глаза смотрят назад. Для других игроков при стрельбе и хуке виден реальный прицел. SpinCrosshair имеет приоритет в сети.", 270.0f);
			MainView.HSplitTop(5.0f, nullptr, &MainView);
			MainView.HSplitTop(20.0f, &Button, &MainView);
			if(DoButton_CheckBox(&g_Config.m_TcSpinCrosshair, "SpinCrosshair", g_Config.m_TcSpinCrosshair, &Button))
				g_Config.m_TcSpinCrosshair ^= 1;
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcSpinCrosshair, &Button, "Показывает вращение другим игрокам. Для непрерывного вращения нужен совместимый сервер.", 270.0f);

			MainView.HSplitTop(5.0f, nullptr, &MainView);
			MainView.HSplitTop(20.0f, &Button, &MainView);
			Button.w = std::min(Button.w, 440.0f);
			Ui()->DoScrollbarOption(&g_Config.m_TcSpinCrosshairSpeed, &g_Config.m_TcSpinCrosshairSpeed, &Button, "Скорость", 10, 600, &CUi::ms_LinearScrollbarScale, 0, " об/мин");
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcSpinCrosshairSpeed, &Button, "Скорость вращения прицела в оборотах в минуту.", 230.0f);

			MainView.HSplitTop(8.0f, nullptr, &MainView);
			MainView.HSplitTop(18.0f, &Button, &MainView);
			SLabelProperties Hint;
			Hint.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.75f));
			const auto &Snap = GameClient()->m_Snap;
			const char *pHint = "Непрерывное вращение при стрельбе и хуке требует сервера TClientModed.";
			if(Client()->State() == IClient::STATE_ONLINE && in_range(Snap.m_LocalClientId, MAX_CLIENTS - 1))
			{
				pHint = Snap.m_apSpinCrosshairs[Snap.m_LocalClientId] ?
					"Сервер поддерживает непрерывное вращение. Твой прицел не меняется." :
					"Обычный сервер. При стрельбе и хуке передаётся реальное направление.";
			}
			Ui()->DoLabel(&Button, pHint, 13.0f, TEXTALIGN_ML, Hint);

			MainView.HSplitTop(8.0f, nullptr, &MainView);
			MainView.HSplitTop(22.0f, &Button, &MainView);
			CUIRect Gear;
			Button.VSplitRight(26.0f, &Button, &Gear);
			if(DoButton_CheckBox(&g_Config.m_TcAnonymousSkin, "Anonymous skin", g_Config.m_TcAnonymousSkin, &Button))
				g_Config.m_TcAnonymousSkin ^= 1;
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcAnonymousSkin, &Button, "Во время игры меняет скин основного игрока по таймеру. Ник и скин дамми остаются прежними.", 270.0f);
			static bool s_ShowSkins = false;
			static CButtonContainer s_Gear;
			TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
			if(DoButton_Menu(&s_Gear, FontIcon::GEAR, s_ShowSkins, &Gear))
				s_ShowSkins = !s_ShowSkins;
			GameClient()->m_Tooltips.DoToolTip(&s_Gear, &Gear, "Открыть или закрыть список разрешённых скинов.", 240.0f);
			TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
			MainView.HSplitTop(5.0f, nullptr, &MainView);
			MainView.HSplitTop(20.0f, &Button, &MainView);
			Ui()->DoScrollbarOption(&g_Config.m_TcAnonymousInterval, &g_Config.m_TcAnonymousInterval, &Button, "Интервал смены", 10, 600, &CUi::ms_LinearScrollbarScale, 0, " с");
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcAnonymousInterval, &Button, "Минимальная пауза между сменами. Выберите хотя бы два скина для чередования.", 270.0f);
			if(s_ShowSkins)
			{
				static int s_aSkinIds[CSkins::NUM_PLAYER_SKINS];
				CUIRect aColumns[2];
				MainView.VSplitMid(&aColumns[0], &aColumns[1], 12.0f);
				const float Height = std::min(32.0f, MainView.h / 8);
				for(int i = 0; i < CSkins::NUM_PLAYER_SKINS; ++i)
				{
					CUIRect &Column = aColumns[i / 8];
					CUIRect Row, Preview, Name, Check;
					Column.HSplitTop(Height, &Row, &Column);
					Row.Margin(1.0f, &Row);
					Row.VSplitLeft(Height * 1.4f, &Preview, &Name);
					Name.VSplitRight(18.0f, &Name, &Check);
					Check.HMargin(std::max(0.0f, (Check.h - 18.0f) / 2), &Check);
					const char *pName = CSkins::VanillaPlayerSkin(i);
					CTeeRenderInfo Info;
					Info.Apply(GameClient()->m_Skins.Find(pName));
					Info.ApplyColors(0, 0, 0);
					Info.m_Size = Height * 0.85f;
					vec2 Offset;
					CRenderTools::GetRenderTeeOffsetToRenderedTee(CAnimState::GetIdle(), &Info, Offset);
					RenderTools()->RenderTee(CAnimState::GetIdle(), &Info, EMOTE_NORMAL, vec2(1, 0), Preview.Center() + Offset, 1.0f);
					Ui()->DoLabel(&Name, pName, 13.0f, TEXTALIGN_ML);
					const int Bit = 1 << i;
					GameClient()->m_Tooltips.DoToolTip(&s_aSkinIds[i], &Check, "Отметьте скины для случайного выбора. Оставьте хотя бы один.", 225.0f);
					if(DoButton_CheckBox(&s_aSkinIds[i], "", (g_Config.m_TcAnonymousMask & Bit) != 0, &Check) && g_Config.m_TcAnonymousMask != Bit)
						g_Config.m_TcAnonymousMask ^= Bit;
				}
			}
		}
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_PROFILES) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_GENERAL);
		RenderSettingsTClientProfiles(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CONFIGS) // TClient
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_PLAYER);
		RenderSettingsTClientConfigs(MainView);
	}
	else if(g_Config.m_UiSettingsPage == SETTINGS_CREDITS)
	{
		GameClient()->m_MenuBackground.ChangePosition(CMenuBackground::POS_SETTINGS_CREDITS);
		RenderSettingsCredits(MainView);
	}
	else
	{
		dbg_assert_failed("ui_settings_page invalid");
	}

	if(NeedRestart)
	{
		CUIRect RestartWarning, RestartButton;
		RestartBar.VSplitRight(125.0f, &RestartWarning, &RestartButton);
		RestartWarning.VSplitRight(10.0f, &RestartWarning, nullptr);
		if(m_NeedRestartUpdate)
		{
			TextRender()->TextColor(1.0f, 0.4f, 0.4f, 1.0f);
			Ui()->DoLabel(&RestartWarning, Localize("DDNet Client needs to be restarted to complete update!"), 14.0f, TEXTALIGN_ML);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		}
		else
		{
			Ui()->DoLabel(&RestartWarning, Localize("You must restart the game for all settings to take effect."), 14.0f, TEXTALIGN_ML);
		}

		static CButtonContainer s_RestartButton;
		if(DoButton_Menu(&s_RestartButton, Localize("Restart"), 0, &RestartButton))
		{
			if(Client()->State() == IClient::STATE_ONLINE || GameClient()->Editor()->HasUnsavedData())
			{
				m_Popup = POPUP_RESTART;
			}
			else
			{
				Client()->Restart();
			}
		}
	}
}

bool CMenus::RenderHslaScrollbars(CUIRect *pRect, unsigned int *pColor, bool Alpha, float DarkestLight)
{
	const unsigned PrevPackedColor = *pColor;
	ColorHSLA Color(*pColor, Alpha);
	const ColorHSLA OriginalColor = Color;
	const char *apLabels[] = {Localize("Hue"), Localize("Sat."), Localize("Lht."), Localize("Alpha")};
	const float SizePerEntry = 20.0f;
	const float MarginPerEntry = 5.0f;
	const float PreviewMargin = 2.5f;
	const float PreviewHeight = 40.0f + 2 * PreviewMargin;
	const float OffY = (SizePerEntry + MarginPerEntry) * (3 + (Alpha ? 1 : 0)) - PreviewHeight;

	CUIRect Preview;
	pRect->VSplitLeft(PreviewHeight, &Preview, pRect);
	Preview.HSplitTop(OffY / 2.0f, nullptr, &Preview);
	Preview.HSplitTop(PreviewHeight, &Preview, nullptr);

	Preview.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);
	Preview.Margin(PreviewMargin, &Preview);
	Preview.Draw(color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight)), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);

	auto &&RenderHueRect = [&](CUIRect *pColorRect) {
		float CurXOff = pColorRect->x;
		const float SizeColor = pColorRect->w / 6;

		// red to yellow
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 0, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		// yellow to green
		CurXOff += SizeColor;
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// green to turquoise
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// turquoise to blue
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 1, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// blue to purple
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// purple to red
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}
	};

	auto &&RenderSaturationRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.s = 0.0f;
		RightColor.s = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderLightingRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.l = DarkestLight;
		RightColor.l = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderAlphaRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColorFull) {
		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(0.0f));
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(1.0f));

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	for(int i = 0; i < 3 + Alpha; i++)
	{
		CUIRect Button, Label;
		pRect->HSplitTop(SizePerEntry, &Button, pRect);
		pRect->HSplitTop(MarginPerEntry, nullptr, pRect);
		Button.VSplitLeft(140.0f, &Label, &Button);
		Label.VMargin(10.0f, &Label);

		Button.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 1.0f);

		CUIRect Rail;
		Button.Margin(2.0f, &Rail);

		char aBuf[32];

		// Hue
		if(i == 0)
			str_format(aBuf, sizeof(aBuf), "%s: %.1f° (%03d)", apLabels[i], Color[i] * 360.0f, round_to_int(Color[i] * 255.0f));
		// Lht
		else if(i == 2)
		{
			// handle internal light clamping, see `UnclampLighting`
			float Lht = DarkestLight + Color[i] * (1.0f - DarkestLight);
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Lht * 100.0f, round_to_int(Color[i] * 255.0f));
		}
		// Sat and Alpha
		else
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Color[i] * 100.0f, round_to_int(Color[i] * 255.0f));
		Ui()->DoLabel(&Label, aBuf, 12.0f, TEXTALIGN_ML);

		ColorRGBA HandleColor;
		Graphics()->TextureClear();
		Graphics()->TrianglesBegin();
		if(i == 0)
		{
			RenderHueRect(&Rail);
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f));
		}
		else if(i == 1)
		{
			RenderSaturationRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f));
		}
		else if(i == 2)
		{
			RenderLightingRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight));
		}
		else if(i == 3)
		{
			RenderAlphaRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight)));
			HandleColor = color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight));
		}
		Graphics()->TrianglesEnd();

		Color[i] = Ui()->DoScrollbarH(&((char *)pColor)[i], &Button, Color[i], &HandleColor);
	}

	if(OriginalColor != Color)
	{
		*pColor = Color.Pack(Alpha);
	}
	return PrevPackedColor != *pColor;
}
