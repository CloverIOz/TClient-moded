#include "players.h"

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <game/client/gameclient.h>
#include <game/collision.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr float STEP = 0.01f;

vec2 Tangent(vec2 Normal)
{
	return vec2(-Normal.y, Normal.x);
}

// Resolve a circle against nearby tile faces and rounded outside corners.
// Combining simultaneous contacts lets the walking tangent turn at inside corners.
vec2 Contact(const CCollision *pMap, vec2 &Pos, float Radius)
{
	vec2 Normal(0, 0);
	const int X = (int)std::floor(Pos.x / 32);
	const int Y = (int)std::floor(Pos.y / 32);
	for(int y = Y - 1; y <= Y + 1; ++y)
		for(int x = X - 1; x <= X + 1; ++x)
		{
			if(!pMap->IsSolid(x * 32 + 16, y * 32 + 16))
				continue;
			const vec2 Origin(x * 32, y * 32);
			const vec2 Offset = Pos - Origin;
			const vec2 Delta = Offset - vec2(std::clamp(Offset.x, 0.f, 32.f), std::clamp(Offset.y, 0.f, 32.f));
			const float D = length(Delta);
			if(D > Radius + 0.1f || D < 0.001f)
				continue;
			Pos += Delta * ((Radius - D) / D);
			Normal += Delta / D;
		}
	return normalize(Normal);
}
}

void CPlayers::RenderSpider()
{
	const auto &Snap = GameClient()->m_Snap;
	auto &S = m_Spider;
	if(!g_Config.m_TcSpider || Client()->State() != IClient::STATE_ONLINE || !Snap.m_pLocalCharacter ||
		Snap.m_LocalClientId < 0 || Snap.m_SpecInfo.m_Active)
	{
		S.m_ClientId = -1;
		return;
	}
	const vec2 Player = GameClient()->m_aClients[Snap.m_LocalClientId].m_RenderPos;
	const float Scale = g_Config.m_TcSpiderSize / 100.f;
	if(S.m_ClientId != Snap.m_LocalClientId || distance(Player, S.m_Pos) > 800)
	{
		S = {};
		S.m_ClientId = Snap.m_LocalClientId;
		S.m_Pos = Player;
		for(int i = 0; i < 40 && !Collision()->CheckPoint(S.m_Pos - vec2(0, 4 + 11 * Scale)); ++i)
			S.m_Pos.y -= 4;
		S.m_Anchor = S.m_Pos - vec2(0, 10 * Scale);
	}
	S.m_Scale = Scale;
	S.m_Remainder += std::clamp(Client()->RenderFrameTime(), 0.f, 0.08f);
	while(S.m_Remainder >= STEP)
	{
		S.m_Remainder -= STEP;
		StepSpider(Player);
	}
	DrawSpider(Player);
}

void CPlayers::StepSpider(vec2 Player)
{
	auto &S = m_Spider;
	const float K = S.m_Scale;
	const float R = 11 * K;
	const vec2 ToPlayer = Player - S.m_Pos;
	const float Dist = length(ToPlayer);
	const vec2 Along = Tangent(S.m_Up);
	S.m_Time += STEP;
	S.m_Cooldown -= STEP;
	S.m_Squash *= 0.89f;

	if(Dist > 160 && (S.m_Mode == CSpider::JUMP || (S.m_Mode == CSpider::WALK && S.m_Time > 0.12f)))
	{
		S.m_Mode = CSpider::SILK;
		S.m_Vel = normalize(ToPlayer) * 220 + S.m_Up * 140;
		S.m_Time = 0;
	}

	vec2 Normal(0, 0);
	if(S.m_Mode == CSpider::WALK)
	{
		// Patrol past the player, turning back only at the outer edge.
		if(Dist > 88 && dot(Along, ToPlayer) * S.m_Dir < -2)
			S.m_Dir *= -1;
		const float Speed = std::clamp(85.f + (Dist - 80) * 4, 78.f, 330.f);
		S.m_Vel = Along * (Speed * S.m_Dir);
		S.m_Pos += S.m_Vel * STEP - S.m_Up * 0.32f;
		Normal = Contact(Collision(), S.m_Pos, R);

		// Probe ahead across gaps and periodically explore a wall or ceiling.
		const vec2 Ahead = S.m_Pos + Along * (S.m_Dir * 24);
		const bool Edge = !Collision()->CheckPoint(Ahead - S.m_Up * (R + 6));
		// Cross over a stationary tee instead of disappearing behind its body.
		const bool Vault = Dist > 42 && Dist < 52 && S.m_Time > 0.65f &&
			dot(ToPlayer, Along) * S.m_Dir > 40 && S.m_Up.y < -0.95f;
		if(S.m_Cooldown <= 0 && (Edge || Vault || S.m_Time > 2 || Dist > 112))
		{
			S.m_Cooldown = 0.24f;
			float Best = 130;
			for(int i = 0; i < 16; ++i)
			{
				const vec2 Ray = direction(i * pi / 8);
				for(float D = R + 4; D <= 128 + R; D += 4)
				{
					vec2 Hit = S.m_Pos + Ray * D;
					const vec2 N = Contact(Collision(), Hit, R);
					if(N == vec2(0, 0))
						continue;
					const float Score = distance(Hit, Player) + 0.15f * D;
					if(D > 32 && Score < Best && (dot(N, S.m_Up) < 0.6f ||
						((Edge || Dist > 112) && dot(Ray, Along) * S.m_Dir > 0.45f)))
					{
						Best = Score;
						S.m_Target = Hit;
						S.m_LandingNormal = N;
					}
					break;
				}
			}
			bool OverPlayer = false;
			if(Vault && Best >= 130)
			{
				vec2 End = S.m_Pos + Along * (S.m_Dir * 100) - S.m_Up;
				const vec2 N = Contact(Collision(), End, R);
				if(dot(N, S.m_Up) > 0.95f && !Collision()->IntersectLine(Player, Player + S.m_Up * (60 + R), nullptr, nullptr))
				{
					S.m_Target = End;
					S.m_LandingNormal = N;
					OverPlayer = true;
				}
			}
			if(Best < 130 || OverPlayer)
			{
				S.m_Start = S.m_Pos;
				S.m_Vel = S.m_Up * (OverPlayer ? 220.f : 84.f);
				S.m_Duration = 0.18f + distance(S.m_Pos, S.m_Target) / 650;
				S.m_Mode = CSpider::JUMP;
				S.m_Time = 0;
			}
		}
		if(Normal == vec2(0, 0) && S.m_Mode == CSpider::WALK)
		{
			S.m_Mode = CSpider::SILK;
			S.m_Time = 0;
		}
	}
	else
	{
		S.m_Planted = false;
		if(S.m_Mode == CSpider::JUMP)
		{
			const float T = std::min(1.f, S.m_Time / S.m_Duration);
			S.m_Pos = mix(S.m_Start, S.m_Target, T) + S.m_Vel * (T * (1 - T));
			const float Turn = std::remainder(angle(S.m_LandingNormal) - angle(S.m_Up), 2 * pi);
			S.m_Up = direction(angle(S.m_Up) + Turn * std::min(1.f, STEP / std::max(STEP, S.m_Duration - S.m_Time)));
		}
		else
		{
			if(S.m_Mode == CSpider::DROP)
				S.m_Vel = vec2(0, 420);
			else
			{
				// A damped spring towards the player, with a tangential swing in open air.
				const vec2 Offset(65 * std::sin(S.m_Time * 4), Dist > 110 ? -38.f : 48.f);
				S.m_Vel += ((ToPlayer + Offset) * 65 - S.m_Vel * 11) * STEP;
				if(length(S.m_Vel) > 760)
					S.m_Vel = normalize(S.m_Vel) * 760;
			}
			S.m_Pos += S.m_Vel * STEP;
			S.m_Up = direction(angle(S.m_Up) + std::remainder(-pi / 2 - angle(S.m_Up), 2 * pi) * 0.12f);
		}
		Normal = Contact(Collision(), S.m_Pos, R);
		if(Normal != vec2(0, 0))
		{
			if(S.m_Mode != CSpider::JUMP || dot(Normal, S.m_LandingNormal) < 0.9f)
				S.m_Dir = dot(Tangent(Normal), ToPlayer) < 0 ? -1 : 1;
			S.m_Mode = CSpider::WALK;
			S.m_Time = 0;
			S.m_Cooldown = 0.4f;
			S.m_Squash = 1;
		}
		else if((S.m_Mode == CSpider::DROP && (ToPlayer.y < -32 || S.m_Time > 0.55f)) ||
			(S.m_Mode == CSpider::JUMP && S.m_Time >= S.m_Duration))
		{
			S.m_Mode = CSpider::SILK;
			S.m_Time = 0;
		}
	}
	if(Normal != vec2(0, 0))
		S.m_Up = direction(angle(S.m_Up) + std::remainder(angle(Normal) - angle(S.m_Up), 2 * pi) * 0.45f);

	// Two alternating groups of four feet. A planted foot stays in world space.
	if(S.m_Mode != CSpider::WALK)
	{
		S.m_Planted = false;
		return;
	}
	const vec2 Side = Tangent(S.m_Up);
	const float Advance = std::clamp(length(S.m_Vel) * STEP / (21 * K), 0.025f, 0.18f);
	S.m_Phase = std::fmod(S.m_Phase + Advance, 1.f);
	for(int i = 0; i < 8; ++i)
	{
		const float Sign = i < 4 ? -1.f : 1.f;
		const float Phase = std::fmod(S.m_Phase + ((i + i / 4) % 2) * 0.5f, 1.f);
		if(!S.m_Planted || Phase < Advance || distance(S.m_aFeet[i], S.m_Pos) > 37 * K)
		{
			const vec2 Root = S.m_Pos + Side * ((Sign * (11 + 4 * (i % 4)) + S.m_Dir * 5) * K);
			vec2 Foot = Root - S.m_Up * R;
			vec2 Hit;
			if(Collision()->IntersectLine(Root + S.m_Up * R, Foot - S.m_Up * R, &Hit, nullptr))
				Foot = Hit;
			S.m_aLift[i] = S.m_Planted ? S.m_aFeet[i] : Foot;
			S.m_aGoal[i] = Foot;
			S.m_aFeet[i] = Foot;
		}
		const float T = std::min(1.f, Phase * 2);
		S.m_aFeet[i] = mix(S.m_aLift[i], S.m_aGoal[i], T * T * (3 - 2 * T)) + S.m_Up * (18 * K * T * (1 - T));
	}
	S.m_Planted = true;
}

void CPlayers::DrawSpider(vec2 Player)
{
	const auto &S = m_Spider;
	const float K = S.m_Scale;
	const vec2 Up = S.m_Up;
	const vec2 Side = Tangent(Up);
	const vec2 Center = S.m_Pos + Up * ((0.55f * std::sin(S.m_Phase * 4 * pi) - 3 * S.m_Squash) * K);
	auto P = [&](float X, float Y) { return Center + (Side * X + Up * Y) * K; };
	auto Color = [](unsigned Value) { return color_cast<ColorRGBA>(ColorHSLA(Value)); };
	const ColorRGBA Body = Color(g_Config.m_TcSpiderBody);
	const ColorRGBA Mark = Color(g_Config.m_TcSpiderMark);
	const ColorRGBA Eye = Color(g_Config.m_TcSpiderEyes);
	const ColorRGBA Ink(Body.r * 0.32f, Body.g * 0.32f, Body.b * 0.32f, 1);
	const ColorRGBA Shine(0.74f, 0.82f, 1, 0.25f);
	const ColorRGBA White(1, 1, 1, 0.9f);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();
	auto Quad = [&](vec2 A, vec2 B, vec2 C, vec2 D, ColorRGBA Tint) {
		Graphics()->SetColor(Tint);
		const IGraphics::CFreeformItem Item(A, B, C, D);
		Graphics()->QuadsDrawFreeform(&Item, 1);
	};
	auto Taper = [&](vec2 A, vec2 B, float W, float End, ColorRGBA Tint) {
		const vec2 N = Tangent(normalize(B - A)) * K;
		Quad(A - N * W, A + N * W, B - N * End, B + N * End, Tint);
	};
	static const auto s_aRing = [] {
		std::array<vec2, 17> aPoints;
		for(int i = 0; i <= 16; ++i)
			aPoints[i] = direction(i * pi / 8);
		return aPoints;
	}();
	auto Oval = [&](vec2 C, float W, float H, ColorRGBA Tint) {
		auto Edge = [&](int I) { return C + (Side * (W * s_aRing[I].x) + Up * (H * s_aRing[I].y)) * K; };
		const int Step = W < 3 ? 2 : 1;
		for(int i = 0; i < 16; i += 2 * Step)
			Quad(C, Edge(i), Edge(i + 2 * Step), Edge(i + Step), Tint);
	};

	if(S.m_Mode == CSpider::DROP || S.m_Mode == CSpider::SILK)
	{
		const vec2 End = S.m_Mode == CSpider::DROP ? S.m_Anchor : Player;
		Taper(Center, End, 1.1f, 0.85f, ColorRGBA(0, 0, 0, 0.25f));
		Taper(Center, End, 0.65f, 0.4f, Color(g_Config.m_TcSpiderSilk));
	}
	if(S.m_Planted)
	{
		const vec2 Floor = S.m_Pos - Up * (10.7f * K);
		Oval(Floor, 17, 1.7f, ColorRGBA(0, 0, 0, 0.13f));
		Oval(Floor, 11, 1, ColorRGBA(0, 0, 0, 0.22f));
	}

	for(int i = 0; i < 8; ++i)
	{
		const float Sign = i < 4 ? -1.f : 1.f;
		const int Row = i % 4;
		const vec2 Hip = P(Sign * (3 + Row), 0);
		const vec2 Foot = S.m_Planted ? S.m_aFeet[i] : P(Sign * (7 + Row * 3), -8 + Row * 2 + std::sin(S.m_Time * 17 + i));
		const vec2 Ankle = Foot + (Up * 4 - Side * Sign * 1.8f) * K;
		// Equal-length two-link IK to the ankle, choosing the outward knee.
		const vec2 Span = Ankle - Hip;
		const float Bone = (10 + Row * 1.85f) * K;
		const float Rise = std::sqrt(std::max(0.f, Bone * Bone - dot(Span, Span) * 0.25f));
		const vec2 Knee = (Hip + Ankle) * 0.5f + normalize(Up * K - Tangent(Span) * Sign) * Rise;
		Taper(Hip, Knee, 2, 1.55f, Ink);
		Taper(Knee, Ankle, 1.55f, 0.94f, Ink);
		Taper(Ankle, Foot, 1.05f, 0.14f, Ink);
		Oval(Knee, 1.7f, 1.7f, Body);
		Oval(Ankle, 1, 1, Body);
		Taper(Hip, Knee, 1.25f, 1, Body);
		Taper(Knee, Ankle, 1, 0.45f, Body);
		Taper(Knee, mix(Knee, Ankle, 0.7f), 0.52f, 0.12f, Shine);
	}

	// Rounded abdomen, short guard hairs and a contrasting hourglass.
	for(int i = 0; i < 13; ++i)
	{
		const float A = i * pi / 12;
		const vec2 V = Side * std::cos(A) + Up * std::sin(A);
		Taper(P(0, 4) + V * (8 * K), P(0, 4) + V * (10.4f * K) + Side * (K * 0.7f), 0.92f, 0, Ink);
	}
	Oval(P(0, 4), 9.5f, 9.1f, Ink);
	Oval(P(0, 4.8f), 8.5f, 7.65f, Body);
	Oval(P(-1, 7), 6.9f, 5, ColorRGBA(0.6f, 0.69f, 0.9f, 0.10f));
	Oval(P(-4, 9), 2, 1, Shine);
	Taper(P(0, 11), P(0, 7.7f), 3, 0.6f, Mark);
	Taper(P(0, 8), P(0, 4.7f), 0.6f, 2.6f, Mark);
	const float Look = std::clamp(dot(Player - Center, Side) / 45.f, -1.f, 1.f);
	const vec2 Head = P(Look * 1.8f, -2.4f);
	Oval(Head, 8.6f, 6.7f, Ink);
	Oval(Head + Up * (0.65f * K), 7.7f, 5.4f, Body);
	Oval(Head + Up * (3.5f * K), 4.7f, 1.1f, Shine);
	for(float Sign : {-1.f, 1.f})
	{
		const vec2 Main = Head + (Side * (Sign * 2.65f + Look * 0.8f) - Up * 0.5f) * K;
		Oval(Main, 2.45f, 2.7f, Ink);
		Oval(Main, 1.82f, 2.1f, Eye);
		Oval(Main + (Up - Side) * (0.69f * K), 0.62f, 0.62f, White);
		Oval(Head + (Side * (Sign * 5.85f + Look * 0.42f) + Up) * K, 0.95f, 1.1f, Eye);
	}
	Graphics()->QuadsEnd();
}
