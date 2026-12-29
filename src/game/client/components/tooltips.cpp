#include <game/client/moded.h>
#include "tooltips.h"
#include <engine/shared/config.h>

#include <base/time.h>

#include <game/client/gameclient.h>
#include <game/client/ui.h>

CTooltips::CTooltips()
{
	CTooltips::OnReset();
}

void CTooltips::OnReset()
{
	ClearActiveTooltip();
	m_Tooltips.clear();
}

void CTooltips::SetActiveTooltip(CTooltip &Tooltip)
{
	m_ActiveTooltip.emplace(Tooltip);
}

inline void CTooltips::ClearActiveTooltip()
{
	m_HoverTime = -1;
	m_ActiveTooltip.reset();
	m_PreviousTooltip.reset();
}

// TClient
void CTooltips::SetFadeTime(const void *pId, float Time)
{
	uintptr_t Id = reinterpret_cast<uintptr_t>(pId);
	const auto It = m_Tooltips.find(Id);
	if(It != m_Tooltips.end())
	{
		It->second.m_FadeTime = Time;
	}
}

void CTooltips::DoToolTip(const void *pId, const CUIRect *pNearRect, const char *pText, float WidthHint)
{
	uintptr_t Id = reinterpret_cast<uintptr_t>(pId);
	const auto &[Entry, WasInserted] = m_Tooltips.try_emplace(Id, CTooltip{
									  pId,
									  *pNearRect,
									  pText,
									  WidthHint,
									  false});
	CTooltip &Tooltip = Entry->second;

	if(!WasInserted)
	{
		Tooltip.m_Rect = *pNearRect; // update in case of window resize
		Tooltip.m_pText = pText; // update in case of language change
		Tooltip.m_WidthHint = WidthHint;
	}

	Tooltip.m_OnScreen = true;

	if(Ui()->HotItem() == Tooltip.m_pId)
	{
		SetActiveTooltip(Tooltip);
	}
}

void CTooltips::OnRender()
{
	// HotItem can survive the last menu frame. Only accept explicit scoreboard
	// tooltips outside the menu, never descriptions inferred from a stale ID.
	const bool MenuActive = GameClient()->m_Menus.IsActive();
	const bool Requested = m_ActiveTooltip && m_ActiveTooltip->get().m_OnScreen;
	if(!Ui()->Enabled() || GameClient()->m_GameConsole.IsActive() || GameClient()->m_Chat.IsActive() ||
		(!MenuActive && (!Requested || !GameClient()->m_Scoreboard.IsActive())) ||
		((Requested || (MenuActive && Ui()->HotItem())) && !Kernel()->RequestInterface<IEngineGraphics>()->WindowActive()))
	{
		if(!m_Tooltips.empty())
			OnReset();
		return;
	}

	if(MenuActive && g_Config.m_TcModedTips && !Requested && Ui()->HotItem() && Ui()->HotItem() == Ui()->NextHotItem())
	{
		const void *pHot = Ui()->HotItem();
		if(const char *pText = Moded::Description(pHot))
		{
			const CUIRect Anchor = {Ui()->MouseX() - 2, Ui()->MouseY() - 2, 4, 4};
			DoToolTip(pHot, &Anchor, pText, 270.0f);
		}
	}
	if(m_ActiveTooltip.has_value())
	{
		CTooltip &Tooltip = m_ActiveTooltip.value();

		if(!Tooltip.m_OnScreen || Ui()->HotItem() != Tooltip.m_pId || !Tooltip.m_Rect.Inside(Ui()->MousePos()))
		{
			Tooltip.m_OnScreen = false;
			ClearActiveTooltip();
			return;
		}
		Tooltip.m_OnScreen = false;

		// Reset hover time if a different tooltip is active.
		// Only reset hover time when rendering, because multiple tooltips can be
		// activated in the same frame, but only the last one should be rendered.
		if(!m_PreviousTooltip.has_value() || m_PreviousTooltip.value().get().m_pText != Tooltip.m_pText)
			m_HoverTime = time_get();
		m_PreviousTooltip.emplace(Tooltip);

		// Delay tooltip until 1 second passed. Start fade-in in the last 0.25 seconds.
		float SecondsBeforeFadeIn = 0.75f;

		SecondsBeforeFadeIn = g_Config.m_TcModedTips ? 0.28f : Tooltip.m_FadeTime;

		const float SecondsSinceActivation = (time_get() - m_HoverTime) / (float)time_freq();
		if(SecondsSinceActivation < SecondsBeforeFadeIn)
			return;
		constexpr float SecondsFadeIn = 0.25f;
		const float AlphaFactor = SecondsSinceActivation < SecondsBeforeFadeIn + SecondsFadeIn ? (SecondsSinceActivation - SecondsBeforeFadeIn) / SecondsFadeIn : 1.0f;

		constexpr float FontSize = 14.0f;
		constexpr float Margin = 5.0f;
		constexpr float Padding = 5.0f;

		const STextBoundingBox BoundingBox = TextRender()->TextBoundingBox(FontSize, Tooltip.m_pText, -1, Tooltip.m_WidthHint);
		CUIRect Rect;
		Rect.w = BoundingBox.m_W + 2 * Padding;
		Rect.h = BoundingBox.m_H + 2 * Padding;

		const CUIRect *pScreen = Ui()->Screen();
		Rect.w = std::min(Rect.w, pScreen->w - 2 * Margin);
		Rect.h = std::min(Rect.h, pScreen->h - 2 * Margin);

		// Try the top side.
		if(Tooltip.m_Rect.y - Rect.h - Margin > pScreen->y)
		{
			Rect.x = std::clamp(Ui()->MouseX() - Rect.w / 2.0f, Margin, pScreen->w - Rect.w - Margin);
			Rect.y = Tooltip.m_Rect.y - Rect.h - Margin;
		}
		// Try the bottom side.
		else if(Tooltip.m_Rect.y + Tooltip.m_Rect.h + Margin < pScreen->h)
		{
			Rect.x = std::clamp(Ui()->MouseX() - Rect.w / 2.0f, Margin, pScreen->w - Rect.w - Margin);
			Rect.y = Tooltip.m_Rect.y + Tooltip.m_Rect.h + Margin;
		}
		// Try the right side.
		else if(Tooltip.m_Rect.x + Tooltip.m_Rect.w + Margin + Rect.w < pScreen->w)
		{
			Rect.x = Tooltip.m_Rect.x + Tooltip.m_Rect.w + Margin;
			Rect.y = std::clamp(Ui()->MouseY() - Rect.h / 2.0f, Margin, pScreen->h - Rect.h - Margin);
		}
		// Try the left side.
		else if(Tooltip.m_Rect.x - Rect.w - Margin > pScreen->x)
		{
			Rect.x = Tooltip.m_Rect.x - Rect.w - Margin;
			Rect.y = std::clamp(Ui()->MouseY() - Rect.h / 2.0f, Margin, pScreen->h - Rect.h - Margin);
		}

		if(g_Config.m_TcModedTips)
		{
			const float Slide = 7.0f * (1 - AlphaFactor) * (1 - AlphaFactor);
			Rect.x = std::clamp(Ui()->MouseX() + 12.0f, Margin, pScreen->w - Rect.w - Margin);
			Rect.y = Ui()->MouseY() + Rect.h + 26 < pScreen->h ? Ui()->MouseY() + 15 + Slide : Ui()->MouseY() - Rect.h - 12 - Slide;
			Rect.y = std::clamp(Rect.y, Margin, pScreen->h - Rect.h - Margin);
		}
		Rect.Draw(ColorRGBA(0.04f, 0.08f, 0.11f, 0.94f * AlphaFactor), IGraphics::CORNER_ALL, Padding);
		Rect.Margin(Padding, &Rect);

		CTextCursor Cursor;
		Cursor.SetPosition(Rect.TopLeft());
		Cursor.m_FontSize = FontSize;
		Cursor.m_LineWidth = Tooltip.m_WidthHint;

		STextContainerIndex TextContainerIndex;
		const unsigned OldRenderFlags = TextRender()->GetRenderFlags();
		TextRender()->SetRenderFlags(OldRenderFlags | TEXT_RENDER_FLAG_ONE_TIME_USE);
		TextRender()->CreateTextContainer(TextContainerIndex, &Cursor, Tooltip.m_pText);
		TextRender()->SetRenderFlags(OldRenderFlags);

		if(TextContainerIndex.Valid())
		{
			ColorRGBA TextColor = TextRender()->DefaultTextColor();
			TextColor.a *= AlphaFactor;
			ColorRGBA OutlineColor = TextRender()->DefaultTextOutlineColor();
			OutlineColor.a *= AlphaFactor;
			TextRender()->RenderTextContainer(TextContainerIndex, TextColor, OutlineColor);
		}

		TextRender()->DeleteTextContainer(TextContainerIndex);

		Tooltip.m_OnScreen = false;
	}
}
