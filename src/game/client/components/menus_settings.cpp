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
#include <cstdlib>
#include <game/client/ui_scrollregion.h>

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
			GameClient()->m_Tooltips.OnReset();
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
		const bool Visual = g_Config.m_UiSettingsPage == SETTINGS_MODED_VISUAL;
		const bool Other = g_Config.m_UiSettingsPage == SETTINGS_MODED_OTHER;
		// Each card contributes only its visible height to the scroll region.
		static CScrollRegion s_aScroll[3];
		auto &Scroll = s_aScroll[Visual ? 0 : Other ? 2 : 1];
		CScrollRegionParams Params;
		Params.m_ScrollUnit = 60.f;
		Params.m_ScrollbarThickness = 13.f;
		Params.m_ScrollbarMargin = 3.f;
		Scroll.Begin(&MainView, &Params);
		enum { WEAPONS, ASTRA, IMPACT, NUM_CARDS };
		static CButtonContainer s_aCardGear[NUM_CARDS];
		static bool s_aExpanded[NUM_CARDS] = {};
		auto Card = [&](int Id, const char *pTitle, const char *pHelp, int *pSetting, int Mode, float Height, auto Render) {
			auto *pGear = &s_aCardGear[Id];
			const float Progress = g_Config.m_TcAnimations && g_Config.m_TcAnimSettings ?
				Moded::Animate(pGear, 3, s_aExpanded[Id], 160) : (s_aExpanded[Id] ? 1.f : 0.f);
			CUIRect Box, Header, Gear;
			MainView.HSplitTop(38 + Height * Progress, &Box, &MainView);
			MainView.HSplitTop(7, nullptr, &MainView);
			if(!Scroll.AddRect(Box))
				return;
			Box.Draw(ColorRGBA(0.55f, 0.7f, 0.95f, 0.24f), IGraphics::CORNER_ALL, 9);
			Box.Margin(1, &Box);
			Box.Draw(ColorRGBA(0.025f, 0.043f, 0.09f, 0.96f), IGraphics::CORNER_ALL, 8);
			Box.Margin(7, &Box);
			Box.HSplitTop(22, &Header, &Box);
			Header.VSplitRight(24, &Header, &Gear);
			if(pSetting)
			{
				if(DoButton_CheckBox(pSetting, pTitle, *pSetting == Mode, &Header))
					*pSetting = *pSetting == Mode ? 0 : Mode;
				GameClient()->m_Tooltips.DoToolTip(pSetting, &Header, pHelp, 275);
			}
			else
				Ui()->DoLabel(&Header, pTitle, 16, TEXTALIGN_ML);
			if(Ui()->DoButton_FontIcon(pGear, FontIcon::GEAR, 0, &Gear, BUTTONFLAG_LEFT))
				s_aExpanded[Id] = !s_aExpanded[Id];
			GameClient()->m_Tooltips.DoToolTip(pGear, &Gear, pHelp, 275);
			if(Box.h > 0.01f && !Scroll.RectClipped(Box))
			{
				Ui()->ClipEnable(&Box);
				Box.h = Height;
				Render(Box);
				Ui()->ClipDisable();
			}
		};

		if(Visual)
		{
			Card(WEAPONS, "Размер оружия", "Размер оружия в руках от 25 до 200%. На физику выстрела не влияет.", nullptr, 0, (float)NUM_WEAPONS * 48.f, [&](CUIRect Area) {
				static const char *s_apNames[] = {"Молоток", "Пистолет", "Дробовик", "Гранатомёт", "Лазер", "Катана"};
				static CLineInputNumber s_aValues[NUM_WEAPONS];
				static CButtonContainer s_aReset[NUM_WEAPONS];
				CTeeRenderInfo Tee;
				Tee.Apply(GameClient()->m_Skins.Find(g_Config.m_ClPlayerSkin));
				Tee.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
				Tee.m_Size = 32;
				for(int i = 0; i < NUM_WEAPONS; ++i)
				{
					CUIRect Line, Preview, Edit, Reset;
					Area.HSplitTop(48, &Line, &Area);
					const auto *pClip = Ui()->ClipArea();
					if((Line.y >= pClip->y + pClip->h || Line.y + Line.h <= pClip->y) && !s_aValues[i].IsActive())
						continue;
					Line.VSplitLeft(140, &Preview, &Line);
					Line.HMargin(14, &Line);
					Line.VSplitRight(22, &Line, &Reset);
					Line.VSplitRight(6, &Line, nullptr);
					Line.VSplitRight(46, &Line, &Edit);
					Line.VSplitRight(8, &Line, nullptr);
					int &Size = CPlayers::WeaponScalePercent(i);
					auto &Input = s_aValues[i];
					Ui()->DoScrollbarOption(&Size, &Size, &Line, s_apNames[i], 25, 200, &CUi::ms_LinearScrollbarScale, 0, "%");
					if(!Input.IsActive())
						Input.SetInteger(Size);
					if(Ui()->DoEditBox(&Input, &Edit, 13))
					{
						const long long Typed = std::strtoll(Input.GetString(), nullptr, 10);
						Size = (int)std::clamp(Typed, 25LL, 200LL);
						if(Typed > 200 || Typed < 0)
							Input.SetInteger(Size);
					}
					if(Ui()->DoButton_FontIcon(&s_aReset[i], FontIcon::ARROW_ROTATE_LEFT, 0, &Reset, BUTTONFLAG_LEFT))
					{
						Size = 100;
						Input.SetInteger(Size);
					}
					GameClient()->m_Tooltips.DoToolTip(&s_aReset[i], &Reset, "Вернуть размер 100%");
					GameClient()->m_Players.WeaponPreview(i, Preview.Center() - vec2(10, 0), Tee);
				}
			});
		}
		else if(!Other)
		{
			Card(ASTRA, "Astra Input", "Сглаживает небольшие поправки позиции. Заменяет активный профиль инпута Best Client.", &g_Config.m_BcInputs, BC_INPUTS_ASTRA, 75, [&](CUIRect Area) {
				CUIRect Line;
				Area.HSplitTop(25, &Line, &Area);
				Ui()->DoScrollbarOption(&g_Config.m_BcAstraInputAmount, &g_Config.m_BcAstraInputAmount, &Line, "Смещение", 1, 40, &CUi::ms_LinearScrollbarScale, 0, " мс");
				Area.HSplitTop(25, &Line, &Area);
				if(DoButton_CheckBox(&g_Config.m_BcAstraInputOthers, "Инпут других игроков", g_Config.m_BcAstraInputOthers, &Line))
					g_Config.m_BcAstraInputOthers ^= 1;
				Ui()->DoScrollbarOption(&g_Config.m_BcAstraInputStability, &g_Config.m_BcAstraInputStability, &Area, "Стабилизация", 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
				GameClient()->m_Tooltips.DoToolTip(&g_Config.m_BcAstraInputStability, &Area, "При нуле поправки позиции видны сразу.");
			});
			Card(IMPACT, "Точка попадания · Impact Point", "Учитывает стены, игроков, рикошеты и баллистику. Круг показывает границу отталкивания по краю хитбокса ти.", &g_Config.m_TcImpact, 1, 270, [&](CUIRect Area) {
				auto Point = [&](int Weapon, const char *pLabel, int &Enabled, unsigned &Color, int &Size, int &Alpha) {
					const bool Blast = Weapon == -1;
					CUIRect Group, Preview, Line, Picker;
					Area.HSplitTop(67, &Group, &Area);
					const auto *pClip = Ui()->ClipArea();
					if(Group.y >= pClip->y + pClip->h + (Blast ? 24.f : 0.f) || Group.y + Group.h <= pClip->y)
						return;
					Group.VSplitLeft(70, &Preview, &Group);
					Group.HSplitTop(21, &Line, &Group);
					Line.VSplitRight(54, &Line, &Picker);
					if(DoButton_CheckBox(&Enabled, pLabel, Enabled, &Line))
						Enabled ^= 1;
					DoButton_ColorPicker(&Picker, &Color, false);
					Group.HSplitTop(21, &Line, &Group);
					Ui()->DoScrollbarOption(&Size, &Size, &Line, Blast ? "Толщина линии" : "Размер точки", 1, Blast ? 6 : 16);
					Group.HSplitTop(21, &Line, &Group);
					Ui()->DoScrollbarOption(&Alpha, &Alpha, &Line, "Непрозрачность", 0, 100, &CUi::ms_LinearScrollbarScale, 0, "%");
					if(Weapon != WEAPON_GRENADE)
						GameClient()->m_Players.ImpactMarker(Blast ? WEAPON_GRENADE : Weapon, Preview.Center() - vec2(0, Blast ? 33.5f : 0.f), true);
				};
				Point(WEAPON_LASER, "Лазер", g_Config.m_TcImpactLaser, g_Config.m_TcImpactLaserColor, g_Config.m_TcImpactLaserSize, g_Config.m_TcImpactLaserAlpha);
				Point(WEAPON_SHOTGUN, "Дробовик", g_Config.m_TcImpactShotgun, g_Config.m_TcImpactShotgunColor, g_Config.m_TcImpactShotgunSize, g_Config.m_TcImpactShotgunAlpha);
				Point(WEAPON_GRENADE, "Гранатомёт", g_Config.m_TcImpactGrenade, g_Config.m_TcImpactGrenadeColor, g_Config.m_TcImpactGrenadeSize, g_Config.m_TcImpactGrenadeAlpha);
				Point(-1, "Радиус взрыва", g_Config.m_TcImpactBlast, g_Config.m_TcImpactBlastColor, g_Config.m_TcImpactBlastSize, g_Config.m_TcImpactBlastAlpha);
			});
		}
		enum { SPIN, DIAGONAL, MORPH, SPIDER, SKINS, NUM_GEARS };
		static CButtonContainer s_aGear[NUM_GEARS];
		static bool s_aOpen[NUM_GEARS] = {};
		constexpr float Pitch = 19.0f;
		constexpr float Padding = 8.0f;
		constexpr float Title = 22.0f;
		constexpr int Rows = CSkins::NUM_PLAYER_SKINS / 2;
		const float FrameHeight = 2 * Padding + Title + 3 * Pitch;
		const float Gap = 7.0f;
		const float BaseHeight = Visual ? 2 * FrameHeight + Gap : 2 * Padding + Title + Pitch;
		const float SkinHeight = 24.f;
		const float aFull[] = {Pitch, Pitch, 2 * Pitch, 3 * Pitch, Pitch + Rows * SkinHeight};
		float aHeight[NUM_GEARS] = {};
		CUIRect Panel = MainView;
		Panel.h = BaseHeight;
		if(Visual)
		{
			for(int i = 0; i < NUM_GEARS; ++i)
			{
				const float Progress = g_Config.m_TcAnimations && g_Config.m_TcAnimSettings ?
					Moded::Animate(&s_aGear[i], 3, s_aOpen[i], 160) : (s_aOpen[i] ? 1.0f : 0.0f);
				aHeight[i] = aFull[i] * Progress;
				Panel.h += aHeight[i];
			}
		}
		if(Visual || Other)
			Scroll.AddRect(Panel);
		auto Frame = [&](const char *pTitle, bool Risk) {
			Panel.Draw(Risk ? ColorRGBA(0.98f, 0.67f, 0.32f, 0.55f) : ColorRGBA(0.55f, 0.7f, 0.95f, 0.24f), IGraphics::CORNER_ALL, 9.0f);
			Panel.Margin(1.0f, &Panel);
			Panel.Draw(ColorRGBA(0.025f, 0.043f, 0.09f, 0.96f), IGraphics::CORNER_ALL, 8.0f);
			Panel.Margin(Padding - 1, &Panel);
			Panel.HSplitTop(Title, &Button, &Panel);
			Ui()->DoLabel(&Button, pTitle, 16.0f, TEXTALIGN_ML);
		};
		CUIRect LocalPanel;
		bool Locked = false;
		if(Visual)
		{
			Panel.HSplitTop(FrameHeight + aHeight[SPIN] + aHeight[DIAGONAL], &Panel, &LocalPanel);
			LocalPanel.HSplitTop(Gap, nullptr, &LocalPanel);
			Frame("Сетевые визуалы · риск блокировки", true);
			CUIRect Lock;
			Button.VSplitRight(24.0f, nullptr, &Lock);
			static CButtonContainer s_Lock;
			bool &Unlocked = GameClient()->m_RiskyVisualsUnlocked;
			if(Ui()->DoButton_FontIcon(&s_Lock, Unlocked ? FontIcon::LOCK_OPEN : FontIcon::LOCK, 0, &Lock, BUTTONFLAG_LEFT))
			{
				Unlocked = !Unlocked;
				if(!Unlocked)
				{
					g_Config.m_TcReverseLook = 0;
					g_Config.m_TcSpinCrosshair = 0;
					g_Config.m_TcDiagonalAim = 0;
					s_aOpen[SPIN] = s_aOpen[DIAGONAL] = false;
				}
			}
			Locked = !Unlocked;
			GameClient()->m_Tooltips.DoToolTip(&s_Lock, &Lock, "Предупреждение: используйте эти функции на свой страх и риск. За них можно получить бан, так как модераторы могут счесть их похожими на визуальные эффекты, скрывающие аимбот.", 310.0f);
		}
		else if(Other)
			Frame("Другое", false);

		auto Row = [&](CUIRect &Area) {
			CUIRect Line;
			Area.HSplitTop(Pitch, &Line, &Area);
			Line.HMargin(1.5f, &Line);
			return Line;
		};
		auto Toggle = [&](int &Value, const char *pLabel, const char *pHint, int Gear = -1) {
			CUIRect Line = Row(Panel);
			if(Locked)
			{
				CUIRect Box;
				Line.VSplitLeft(Line.h, &Box, &Line);
				Box.Margin(2.0f, &Box);
				Box.Draw(ColorRGBA(1, 1, 1, 0.12f), IGraphics::CORNER_ALL, 3.0f);
				Line.VSplitLeft(5.0f, nullptr, &Line);
				TextRender()->TextColor(0.6f, 0.64f, 0.72f, 1.0f);
				Ui()->DoLabel(&Line, pLabel, 12.0f, TEXTALIGN_ML);
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				return false;
			}
			if(Gear >= 0)
			{
				CUIRect Icon;
				Line.VSplitRight(24.0f, &Line, &Icon);
				Line.VSplitRight(4.0f, &Line, nullptr);
				TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
				if(DoButton_Menu(&s_aGear[Gear], FontIcon::GEAR, s_aOpen[Gear], &Icon))
					s_aOpen[Gear] = !s_aOpen[Gear];
				TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
				GameClient()->m_Tooltips.DoToolTip(&s_aGear[Gear], &Icon, s_aOpen[Gear] ? "Свернуть настройки" : "Открыть настройки");
			}
			const bool Changed = DoButton_CheckBox(&Value, pLabel, Value, &Line);
			if(Changed)
				Value ^= 1;
			GameClient()->m_Tooltips.DoToolTip(&Value, &Line, pHint, 270.0f);
			return Changed && Value;
		};
		auto Details = [&](int Gear, auto Render) {
			if(aHeight[Gear] < 0.01f)
				return;
			CUIRect Area;
			Panel.HSplitTop(aHeight[Gear], &Area, &Panel);
			if(Locked || Scroll.RectClipped(Area))
				return;
			Area.VSplitLeft(21.0f, nullptr, &Area);
			Ui()->ClipEnable(&Area);
			Area.h = aFull[Gear];
			Render(Area);
			Ui()->ClipDisable();
		};
		auto Slider = [&](CUIRect &Area, int &Value, const char *pLabel, int Min, int Max, const char *pUnit, const char *pHint) {
			CUIRect Line = Row(Area);
			Ui()->DoScrollbarOption(&Value, &Value, &Line, pLabel, Min, Max, &CUi::ms_LinearScrollbarScale, 0, pUnit);
			GameClient()->m_Tooltips.DoToolTip(&Value, &Line, pHint, 260.0f);
		};

		if(Other)
			Toggle(g_Config.m_TcSessionChat, "История чата за сессию (4096 сообщений)", "Откройте чат и прокручивайте колесом вверх. При отключении останутся 64 сообщения. История очищается при новом подключении.");
		else if(Visual)
		{
			Toggle(g_Config.m_TcReverseLook, "Разворот взгляда на 180°", "Глаза смотрят назад. В сети вращение имеет приоритет. При стрельбе и хуке передаётся реальный прицел.");
			if(Toggle(g_Config.m_TcSpinCrosshair, "SpinCrosshair", "Плавно вращает прицел для других игроков. Непрерывное вращение при стрельбе и хуке требует совместимого сервера.", SPIN))
				g_Config.m_TcDiagonalAim = 0;
			Details(SPIN, [&](CUIRect Area) {
				Slider(Area, g_Config.m_TcSpinCrosshairSpeed, "Скорость", 10, 600, " об/мин", "Число полных оборотов за минуту.");
			});
			if(Toggle(g_Config.m_TcDiagonalAim, "Вращение прицела на 45°", "Чередует четыре диагонали для других игроков. При выстреле и хуке передаётся реальное направление. Отключает плавный спин.", DIAGONAL))
				g_Config.m_TcSpinCrosshair = 0;
			Details(DIAGONAL, [&](CUIRect Area) {
				Slider(Area, g_Config.m_TcDiagonalMs, "Шаг", 80, 500, " мс", "Сколько времени удерживать каждую диагональ.");
			});
			Locked = false;
			Panel = LocalPanel;
			Frame("Локальные визуалы", false);
			Toggle(g_Config.m_TcMorphSpawn, "Morph Spawn", "Яйцо раскрывается в точке спавна. Можно сразу двигаться или использовать хук. Эффект виден только вам.", MORPH);
			Details(MORPH, [&](CUIRect Area) {
				Slider(Area, g_Config.m_TcMorphSpawnMs, "Длительность", 350, 1600, " мс", "Время от появления оболочки до исчезновения осколков.");
				CUIRect Line = Row(Area), Color;
				Line.VSplitRight(54.0f, &Line, &Color);
				Ui()->DoLabel(&Line, "Цвет оболочки и осколков", 13.0f, TEXTALIGN_ML);
				DoButton_ColorPicker(&Color, &g_Config.m_TcMorphSpawnColor, false);
				GameClient()->m_Tooltips.DoToolTip(&g_Config.m_TcMorphSpawnColor, &Color, "Выбрать цвет акцента Morph Spawn");
			});
			Toggle(g_Config.m_TcSpider, "Паук питомец", "Бегает по стенам и потолку, прыгает и догоняет вас на паутине. Виден только вам.", SPIDER);
			Details(SPIDER, [&](CUIRect Area) {
				Slider(Area, g_Config.m_TcSpiderSize, "Размер", 60, 150, "%", "Масштаб тела, лап, области столкновения и нити.");
				auto Colors = [&](const char *pLeft, unsigned &LeftColor, const char *pRight, unsigned &RightColor) {
					CUIRect Cells[2], Picker;
					Row(Area).VSplitMid(&Cells[0], &Cells[1], 14.0f);
					for(int i = 0; i < 2; ++i)
					{
						unsigned *pValue = i ? &RightColor : &LeftColor;
						const char *pLabel = i ? pRight : pLeft;
						Cells[i].VSplitRight(45.0f, &Cells[i], &Picker);
						Ui()->DoLabel(&Cells[i], pLabel, 13.0f, TEXTALIGN_ML);
						DoButton_ColorPicker(&Picker, pValue, false);
						GameClient()->m_Tooltips.DoToolTip(pValue, &Picker, pLabel);
					}
				};
				Colors("Цвет тела", g_Config.m_TcSpiderBody, "Цвет отметины", g_Config.m_TcSpiderMark);
				Colors("Цвет глаз", g_Config.m_TcSpiderEyes, "Цвет паутины", g_Config.m_TcSpiderSilk);
			});
			Toggle(g_Config.m_TcAnonymousSkin, "Anonymous skin", "Во время игры меняет ванильный скин основного игрока по таймеру. Ник и дамми остаются прежними.", SKINS);
			Details(SKINS, [&](CUIRect Area) {
				Slider(Area, g_Config.m_TcAnonymousInterval, "Интервал смены", 10, 600, " с", "Минимальная пауза между сменами. Выберите два или больше скинов для чередования.");
				static int s_aSkinIds[CSkins::NUM_PLAYER_SKINS];
				CUIRect aColumns[2];
				Area.VSplitMid(&aColumns[0], &aColumns[1], 12.0f);
				const float Height = SkinHeight;
				for(int i = 0; i < CSkins::NUM_PLAYER_SKINS; ++i)
				{
					CUIRect &Column = aColumns[i / Rows];
					CUIRect Cell, Preview, Name, Check;
					Column.HSplitTop(Height, &Cell, &Column);
					const auto *pClip = Ui()->ClipArea();
					if(Cell.y >= pClip->y + pClip->h || Cell.y + Cell.h <= pClip->y)
						continue;
					Cell.Margin(1.0f, &Cell);
					Cell.VSplitLeft(Height * 1.4f, &Preview, &Name);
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
			});
		}
		Scroll.End();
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
