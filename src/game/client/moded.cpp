// TClientModed. Rendering and process controls adapted from BestProject Team (MIT).
#include "moded.h"

#include <base/time.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#if defined(CONF_FAMILY_WINDOWS)
#include <future>
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace Moded
{
bool g_Fog = false;
vec2 g_Center;
vec2 g_Half;
static float s_ParticleFraction = 1.0f;

#if defined(CONF_FAMILY_WINDOWS)
// Keep handles only for processes whose elevated priority we actually changed.
// Restore on opt-out or shutdown. Never raise a process with low priority.
static std::future<void> s_PriorityJob;
static void UpdateDiscord(bool Normalize)
{
	static std::vector<std::pair<HANDLE, DWORD>> s_vChanged;
	for(auto It = s_vChanged.begin(); It != s_vChanged.end();)
	{
		if(Normalize && WaitForSingleObject(It->first, 0) == WAIT_TIMEOUT)
		{
			++It;
			continue;
		}
		if(!Normalize && GetPriorityClass(It->first) == NORMAL_PRIORITY_CLASS)
			SetPriorityClass(It->first, It->second);
		CloseHandle(It->first);
		It = s_vChanged.erase(It);
	}
	if(!Normalize)
		return;
	HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if(Snapshot == INVALID_HANDLE_VALUE)
		return;
	PROCESSENTRY32W Entry{};
	Entry.dwSize = sizeof(Entry);
	for(BOOL Valid = Process32FirstW(Snapshot, &Entry); Valid; Valid = Process32NextW(Snapshot, &Entry))
	{
		if(_wcsicmp(Entry.szExeFile, L"Discord.exe") && _wcsicmp(Entry.szExeFile, L"DiscordCanary.exe") &&
			_wcsicmp(Entry.szExeFile, L"DiscordPTB.exe") && _wcsicmp(Entry.szExeFile, L"DiscordSystemHelper.exe"))
			continue;
		HANDLE Proc = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, Entry.th32ProcessID);
		if(!Proc)
			continue;
		const DWORD Priority = GetPriorityClass(Proc);
		if((Priority == HIGH_PRIORITY_CLASS || Priority == ABOVE_NORMAL_PRIORITY_CLASS) && SetPriorityClass(Proc, NORMAL_PRIORITY_CLASS))
			s_vChanged.emplace_back(Proc, Priority);
		else
			CloseHandle(Proc);
	}
	CloseHandle(Snapshot);
}

static void UpdatePriority()
{
	static bool s_High = false;
	static DWORD s_Previous = NORMAL_PRIORITY_CLASS;
	if(s_High != !!g_Config.m_BcHighProcessPriority)
	{
		s_High = !s_High;
		if(s_High)
			s_Previous = GetPriorityClass(GetCurrentProcess());
		SetPriorityClass(GetCurrentProcess(), s_High ? HIGH_PRIORITY_CLASS : s_Previous);
	}
	static bool s_Normalize = false;
	static int64_t s_NextCheck = 0;
	if(s_Normalize == !!g_Config.m_BcDiscordNormalProcessPriority && (!s_Normalize || time_get() < s_NextCheck))
		return;
	if(s_PriorityJob.valid() && s_PriorityJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
		return;
	s_Normalize = g_Config.m_BcDiscordNormalProcessPriority;
	s_NextCheck = time_get() + time_freq() * 30;
	s_PriorityJob = std::async(std::launch::async, UpdateDiscord, s_Normalize);
}
#endif

void Shutdown()
{
#if defined(CONF_FAMILY_WINDOWS)
	if(s_PriorityJob.valid())
		s_PriorityJob.wait();
	UpdateDiscord(false);
#endif
}

void Update(CGameClient &Game)
{
#if defined(CONF_FAMILY_WINDOWS)
	UpdatePriority();
#endif
	static bool s_BetterFont = false;
	const bool BetterFont = g_Config.m_BcMenuUiStyle && g_Config.m_BcMenuUiBetterFont;
	static int s_Scale = 100;
	if(BetterFont != s_BetterFont || s_Scale != g_Config.m_UiScale)
	{
		s_BetterFont = BetterFont;
		s_Scale = g_Config.m_UiScale;
		Game.TextRender()->SetCustomFace(BetterFont ? "Inter 24pt SemiBold" : g_Config.m_TcCustomFont);
		Game.Client()->OnWindowResize();
	}
	const bool InGame = Game.Client()->State() == IClient::STATE_ONLINE || Game.Client()->State() == IClient::STATE_DEMOPLAYBACK;
	g_Fog = InGame && g_Config.m_BcOptimizer && g_Config.m_BcOptimizerFpsFog;
	if(g_Fog)
	{
		g_Center = Game.m_Camera.m_Center;
		if(g_Config.m_BcOptimizerFpsFogMode)
		{
			Game.Graphics()->CalcScreenParams(Game.Graphics()->ScreenAspect(), Game.m_Camera.m_Zoom, &g_Half.x, &g_Half.y);
			g_Half *= g_Config.m_BcOptimizerFpsFogZoomPercent / 200.0f;
		}
		else
			g_Half = vec2(1, 1) * (32.0f * g_Config.m_BcOptimizerFpsFogRadiusTiles);
	}

	// Reduce new effects only. Smooth frame-time spikes and recover gradually.
	if(InGame && g_Config.m_BcOptimizer && g_Config.m_TcFxBudget)
	{
		const float Dt = std::clamp(Game.Client()->RenderFrameTime(), 0.0001f, 0.1f);
		const float Target = std::clamp(1.0f / (Dt * g_Config.m_TcFxTarget), 0.1f, 1.0f);
		s_ParticleFraction += (Target - s_ParticleFraction) * Dt * (Target < s_ParticleFraction ? 6.0f : 2.0f);
	}
	else
		s_ParticleFraction = 1.0f;
}

bool AllowParticle()
{
	static float s_Credit = 0;
	s_Credit += s_ParticleFraction;
	if(s_Credit < 1)
		return false;
	s_Credit -= 1;
	return true;
}

void DrawLimit(CGameClient &Game)
{
	if(!g_Fog || !g_Config.m_BcOptimizerFpsFogRenderRect)
		return;
	auto *pG = Game.Graphics();
	const auto Screen = pG->GetScreen();
	float Width, Height;
	pG->CalcScreenParams(pG->ScreenAspect(), Game.m_Camera.m_Zoom, &Width, &Height);
	pG->MapScreen(CScreenRect(g_Center.x - Width / 2, g_Center.y - Height / 2, Width, Height));
	const vec2 A = g_Center - g_Half;
	const vec2 B = g_Center + g_Half;
	const IGraphics::CLineItem aLines[] = {{A.x,A.y,B.x,A.y},{B.x,A.y,B.x,B.y},{B.x,B.y,A.x,B.y},{A.x,B.y,A.x,A.y}};
	pG->TextureClear();
	pG->LinesBegin();
	pG->SetColor(0.38f, 0.91f, 0.94f, 0.8f);
	pG->LinesDraw(aLines, 4);
	pG->LinesEnd();
	pG->MapScreen(Screen);
}

float Animate(const void *pId, int Channel, bool Target, int Ms)
{
	// Fixed-size cache for immediate-mode widgets, including dynamic lists.
	struct SState
	{
		const void *m_pId;
		int64_t m_Last;
		float m_Value;
	};
	static SState s_aaStates[4][1024]{};
	const auto Hash = reinterpret_cast<uintptr_t>(pId) * 2654435761U;
	auto &State = s_aaStates[Channel][(Hash >> 22) & 1023];
	const int64_t Now = time_get();
	if(State.m_pId != pId || Now - State.m_Last > time_freq() / 3)
		State = {pId, Now, Target ? 1.0f : 0.0f};
	const float Step = 1000.0f * (Now - State.m_Last) / time_freq() / Ms;
	State.m_Last = Now;
	// A one-frame click should remain visible even at high refresh rates.
	if(Channel == 1 && Target)
		State.m_Value = std::max(State.m_Value, 0.45f);
	State.m_Value = std::clamp(State.m_Value + (Target ? Step : -Step), 0.0f, 1.0f);
	const float T = State.m_Value;
	return T * T * (3.0f - 2.0f * T);
}

float Reveal(int &Previous, int Current, int64_t &Start, int Duration)
{
	const auto Now = time_get();
	if(Previous != Current)
	{
		Previous = Current;
		Start = Now;
	}
	const float Remain = std::clamp(1.0f - 1000.0f * (Now - Start) / time_freq() / Duration, 0.0f, 1.0f);
	return Remain * Remain * Remain;
}

const char *Description(const void *pId)
{
	static const std::unordered_map<const void *, const char *> s_Descriptions{
#define MACRO_CONFIG_INT(Name, ScriptName, Def, Min, Max, Flags, Desc) {&g_Config.m_##Name, Desc},
#define MACRO_CONFIG_COL(Name, ScriptName, Def, Flags, Desc) {&g_Config.m_##Name, Desc},
#define MACRO_CONFIG_STR(Name, ScriptName, Len, Def, Flags, Desc) {&g_Config.m_##Name, Desc},
#define SET_CONFIG_DOMAIN(Domain)
#include <engine/shared/config_includes.h>
#undef MACRO_CONFIG_INT
#undef MACRO_CONFIG_COL
#undef MACRO_CONFIG_STR
#undef SET_CONFIG_DOMAIN
	};
	const auto It = s_Descriptions.find(pId);
	return It == s_Descriptions.end() ? nullptr : It->second;
}
}
