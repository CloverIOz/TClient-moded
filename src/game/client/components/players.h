/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#ifndef GAME_CLIENT_COMPONENTS_PLAYERS_H
#define GAME_CLIENT_COMPONENTS_PLAYERS_H
#include <generated/protocol.h>

#include <game/client/component.h>
#include <game/client/render.h>

class CPlayers : public CComponent
{
	friend class CGhost;

	struct CSpider
	{
		enum EMode { WALK, JUMP, SILK, HANG, FALL };
		enum EAction { NONE, ROAM, CLIMB, DANGLE, LEAP, REST };
		EAction m_Last = NONE;
		vec2 m_Previous{}, m_Motion{};
		float m_Idle = 0, m_Decision = 0, m_Rest = 0, m_Rope = 0, m_Search = 0;
		bool m_Spec = false, m_Fallback = false;
		EMode m_Mode = WALK;
		vec2 m_Pos{}, m_Vel{}, m_Up{0, -1}, m_Start{}, m_Target{}, m_LandingNormal{}, m_Anchor{};
		vec2 m_aFeet[8]{}, m_aLift[8]{}, m_aGoal[8]{};
		float m_Time = 0, m_Phase = 0, m_Remainder = 0, m_Squash = 0, m_Cooldown = 0;
		float m_Dir = 1, m_Scale = 1, m_Duration = 0;
		int m_ClientId = -1;
		bool m_Planted = false;
	} m_Spider;
	void PlaceSpider(vec2 Player);
	void RenderSpider();
	struct CImpactCache
	{
		int m_Weapon = -1;
		vec2 m_Start{}, m_Target{}, m_End{};
		float m_Speed{}, m_Curvature{}, m_Lifetime{};
		float m_Reach{}, m_BounceCost{}, m_Bounces{};
		int m_Rate{}, m_OldTeleport{};
		int m_GameTick{}, m_PredTick{}, m_Owner{};
		bool m_Visible = false;
	} m_Impact;
	void RenderImpact();
	bool TraceImpact(int Weapon, vec2 &Pos, vec2 Dir);
	void StepSpider(vec2 Player);
	void DrawSpider(vec2 Player);

	struct CMorphSpawn
	{
		vec2 m_Position = vec2(0, 0);
		int64_t m_Start = 0;
		int m_DurationMs = 0;
		int m_ClientId = -1;
		float m_Progress = 0.0f;
		bool m_Exited = false;
	};
	// Keep earlier bursts alive across rapid consecutive resets.
	CMorphSpawn m_aMorphs[4];
	bool m_HideLocalTee = false;
	bool m_MorphActive = false;
	void UpdateMorphSpawn();
	void DrawMorphSpawn(const CMorphSpawn &Morph);

	void RenderHand6(const CTeeRenderInfo *pInfo, vec2 HandPos, float HandAngle, float Alpha);
	void RenderHand7(const CTeeRenderInfo *pInfo, vec2 HandPos, float HandAngle, float Alpha);

	void RenderHand(const CTeeRenderInfo *pInfo, vec2 CenterPos, vec2 Dir, float AngleOffset, vec2 PostRotOffset, float Alpha);
	void RenderPlayer(
		const CScreenRect &ScreenRect,
		const CNetObj_Character *pPrevChar,
		const CNetObj_Character *pPlayerChar,
		const CTeeRenderInfo *pRenderInfo,
		int ClientId,
		float Intra = 0.f,
		bool RenderGhost = false);

	void RenderHook(
		const CScreenRect &ScreenRect,
		const CNetObj_Character *pPrevChar,
		const CNetObj_Character *pPlayerChar,
		const CTeeRenderInfo *pRenderInfo,
		int ClientId,
		float Intra = 0.f);
	void RenderHookCollLine(
		const CScreenRect &ScreenRect,
		const CNetObj_Character *pPrevChar,
		const CNetObj_Character *pPlayerChar,
		int ClientId);
	bool IsPlayerInfoAvailable(int ClientId) const;

	int m_WeaponEmoteQuadContainerIndex;
	int m_aWeaponSpriteMuzzleQuadContainerIndex[NUM_WEAPONS];

	void CreateNinjaTeeRenderInfo();
	void CreateSpectatorTeeRenderInfo();

	std::shared_ptr<CManagedTeeRenderInfo> m_pNinjaTeeRenderInfo;
	std::shared_ptr<CManagedTeeRenderInfo> m_pSpectatorTeeRenderInfo;

public:
	float GetPlayerTargetAngle(
		const CNetObj_Character *pPrevChar,
		const CNetObj_Character *pPlayerChar,
		int ClientId,
		float Intra = 0.0f);

	int Sizeof() const override { return sizeof(*this); }
	void OnInit() override;
	void OnReset() override;
	static int &WeaponScalePercent(int Weapon);
	void WeaponPreview(int Weapon, vec2 Pos, const CTeeRenderInfo &Tee);
	void ImpactMarker(int Weapon, vec2 Pos, bool Preview);
	void ResetSpider() { m_Spider.m_ClientId = -1; }
	void StartMorphSpawn(vec2 Position);
	void RenderMorphSpawn();
	void OnRender() override;

	const std::shared_ptr<CManagedTeeRenderInfo> &NinjaTeeRenderInfo() const { return m_pNinjaTeeRenderInfo; }
	const std::shared_ptr<CManagedTeeRenderInfo> &SpectatorTeeRenderInfo() const { return m_pSpectatorTeeRenderInfo; }
};

#endif
