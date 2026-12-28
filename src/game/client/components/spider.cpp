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
// March in quarter tiles, then refine only the first hit. All probes have a
// fixed local budget, independent of map size and render frame rate.
bool Probe(const CCollision *pMap, vec2 Origin, vec2 Ray, float Range, vec2 &Hit, vec2 &Normal)
{
	for(float D = 8; D <= Range; D += 8)
	{
		vec2 B = Origin + Ray * D;
		if(!pMap->CheckPoint(B))
			continue;
		vec2 A = B - Ray * 8;
		for(int i = 0; i < 4; ++i)
		{
			const vec2 Mid = (A + B) * 0.5f;
			if(pMap->CheckPoint(Mid))
				B = Mid;
			else
				A = Mid;
		}
		Hit = B;
		Normal = pMap->CheckPoint(vec2(B.x, A.y)) ? vec2(Ray.x > 0 ? -1 : 1, 0) : vec2(0, Ray.y > 0 ? -1 : 1);
		return true;
	}
	return false;
}
}

void CPlayers::PlaceSpider(vec2 Player)
{
	auto &S = m_Spider;
	const float R = 11 * S.m_Scale;
	float Best = 10000;
	S.m_Pos = Player;
	S.m_Mode = CSpider::FALL;
	for(int i = 0; i < 24; ++i)
	{
		const vec2 Ray = direction(i * pi / 12);
		const vec2 Origin = Player + (i < 6 ? vec2((i % 2 ? 1 : -1) * (48 + i / 2 * 20), 0) : vec2(0, 0));
		vec2 Hit, N;
		if(Collision()->CheckPoint(Origin) || !Probe(Collision(), Origin, i < 6 ? vec2(0, 1) : Ray, 160, Hit, N))
			continue;
		vec2 Pos = Hit + N * R;
		const vec2 Up = Contact(Collision(), Pos, R);
		const float D = distance(Player, Pos);
		const float Score = std::abs(D - 64) + (N.y > 0 ? 45 : 0);
		if(Score < Best && Up != vec2(0, 0) && !Collision()->CheckPoint(Pos))
		{
			Best = Score;
			S.m_Mode = CSpider::WALK;
			S.m_Pos = Pos;
			S.m_Up = Up;
		}
	}
	S.m_Previous = Player;
	S.m_Decision = random_float(0.5f, 1.2f);
	S.m_Dir = random_float() < 0.5f ? -1 : 1;
	S.m_Remainder = STEP;
}

void CPlayers::RenderSpider()
{
	const auto &Snap = GameClient()->m_Snap;
	auto &S = m_Spider;
	const bool Spec = Snap.m_SpecInfo.m_Active;
	if(!g_Config.m_TcSpider || Client()->State() != IClient::STATE_ONLINE ||
		(!Spec && (!Snap.m_pLocalCharacter || Snap.m_LocalClientId < 0)))
	{
		ResetSpider();
		return;
	}
	const vec2 Player = Spec ? GameClient()->m_Camera.m_Center : GameClient()->m_aClients[Snap.m_LocalClientId].m_RenderPos;
	const int Id = Spec ? -2 : Snap.m_LocalClientId;
	const float Scale = g_Config.m_TcSpiderSize / 100.f;
	if(S.m_ClientId != Id || distance(Player, S.m_Pos) > 800 || distance(Player, S.m_Previous) > 160)
	{
		S = {};
		S.m_ClientId = Id;
		S.m_Spec = Spec;
		S.m_Scale = Scale;
		PlaceSpider(Player);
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
	const vec2 Delta = Player - S.m_Previous;
	S.m_Previous = Player;
	S.m_Motion = mix(S.m_Motion, Delta / STEP, 0.14f);
	S.m_Idle = length(Delta) > 0.2f ? 0 : S.m_Idle + STEP;
	const bool Idle = S.m_Idle > 0.45f;
	S.m_Time += STEP;
	S.m_Cooldown -= STEP;
	S.m_Search -= STEP;
	S.m_Decision -= STEP;
	S.m_Rest -= STEP;
	S.m_Squash *= 0.89f;

	// Idle casts prefer nearby walls and ceilings. During pursuit lead the
	// moving target, and preserve lateral momentum when changing anchors.
	auto Cast = [&](bool Explore) {
		const vec2 Ahead = Player + normalize(S.m_Motion) * std::min(112.f, length(S.m_Motion) * 0.28f);
		float Best = 10000;
		vec2 Anchor;
		// Four grazing rays also find the floor ahead on long, flat runs.
		for(int i = 0; i < 24; ++i)
		{
			const vec2 Ray = i < 20 ? direction(i * pi / 10) :
				normalize(vec2(i % 2 ? 240 : -240, i < 22 ? R : -R));
			vec2 Hit, N;
			if(!Probe(Collision(), S.m_Pos, Ray, Explore ? 320 : 384, Hit, N))
				continue;
			const float D = distance(Hit, S.m_Pos);
			if(D < (Explore ? 32 : R + 2) || (Explore && (N.y < 0 || dot(N, S.m_Up) > 0.95f || distance(Hit, Player) > 256)))
				continue;
			const float Score = Explore ? D + random_float(0.f, 64.f) :
				distance(Hit, Ahead) + 0.12f * D - 30 * N.y;
			if(Score < Best)
			{
				Best = Score;
				Anchor = Hit;
			}
		}
		if(Best == 10000 && (Explore || S.m_Spec))
			return false;
		S.m_Fallback = Best == 10000;
		S.m_Anchor = S.m_Fallback ? Player : Anchor;
		S.m_Rope = distance(S.m_Pos, S.m_Anchor);
		S.m_Search = 0.24f;
		if(S.m_Mode == CSpider::WALK)
			S.m_Vel = S.m_Up * 155 + normalize(S.m_Anchor - S.m_Pos) * 115;
		S.m_Mode = CSpider::SILK;
		S.m_Time = 0;
		return true;
	};

	const bool Chase = Dist > (Idle ? 256 : 150);
	if(!Idle || Chase)
		S.m_Rest = 0;
	if(Chase && S.m_Search <= 0 && (S.m_Mode != CSpider::WALK || S.m_Time > 0.14f))
	{
		S.m_Search = 0.25f;
		Cast(false);
	}

	bool Leap = false;
	if(S.m_Mode == CSpider::WALK && Idle && !Chase && S.m_Decision <= 0)
	{
		CSpider::EAction Action = CSpider::NONE;
		const int First = S.m_Up.y > 0.95f && random_float() < 0.6f ? CSpider::DANGLE - 1 : (int)random_float(5.f);
		for(int i = 0; i < 5 && Action == CSpider::NONE; ++i)
		{
			const auto Choice = static_cast<CSpider::EAction>(1 + (First + i) % 5);
			if(Choice == S.m_Last)
				continue;
			if(Choice == CSpider::CLIMB && !Cast(true))
				continue;
			if(Choice == CSpider::DANGLE)
			{
				if(S.m_Up.y < 0.95f)
					continue;
				vec2 Hit, N;
				float Free = 160;
				if(Probe(Collision(), S.m_Pos, vec2(0, 1), 192, Hit, N))
					Free = std::min(Free, Hit.y - S.m_Pos.y - R - 4);
				if(Free < 64)
					continue;
				S.m_Anchor = S.m_Pos - vec2(0, R);
				S.m_Rope = random_float(64.f, Free);
				S.m_Duration = random_float(2.f, 4.f);
				S.m_Mode = CSpider::HANG;
				S.m_Time = STEP; // Clear the ceiling before the first contact test.
			}
			if(Choice == CSpider::REST)
				S.m_Rest = random_float(1.2f, 2.4f);
			if(Choice == CSpider::ROAM || Choice == CSpider::LEAP)
				S.m_Dir = random_float() < 0.5f ? -1 : 1;
			if(Choice == CSpider::LEAP)
			{
				Leap = true;
				S.m_Cooldown = 0;
			}
			Action = Choice;
		}
		S.m_Last = Action;
		S.m_Decision = std::max(0.f, S.m_Rest) + random_float(1.1f, 2.5f);
	}

	vec2 Normal(0, 0);
	if(S.m_Mode == CSpider::WALK)
	{
		if(Dist > (Idle ? 224 : 88) && dot(Along, ToPlayer) * S.m_Dir < -2)
		{
			S.m_Dir *= -1;
			if(Idle && !Chase)
				S.m_Rest = random_float(0.35f, 1.1f);
		}
		const float Speed = S.m_Rest > 0 ? 0.f : Idle && !Chase ? 76.f : std::clamp(85.f + (Dist - 80) * 5, 78.f, 640.f);
		S.m_Vel = Along * (Speed * S.m_Dir);
		S.m_Pos += S.m_Vel * STEP - S.m_Up * 0.32f;
		Normal = Contact(Collision(), S.m_Pos, R);

		const vec2 Ahead = S.m_Pos + Along * (S.m_Dir * 24);
		const bool Edge = !Collision()->CheckPoint(Ahead - S.m_Up * (R + 6));
		if(Speed > 0 && S.m_Cooldown <= 0 && (Leap || (Edge && (!Idle || S.m_Last != CSpider::LEAP))))
		{
			S.m_Cooldown = Leap ? 3.f : 0.25f;
			for(float D : {112.f, 80.f, 48.f})
			{
				const vec2 End = S.m_Pos + Along * (S.m_Dir * D);
				vec2 Hit, N;
				if(!Probe(Collision(), End + S.m_Up * 32, -S.m_Up, 96, Hit, N) ||
					distance(Hit, Player) > std::max(250.f, Dist) || dot(N, S.m_Up) < 0.8f)
					continue;
				if(Idle)
					S.m_Last = CSpider::LEAP;
				S.m_Target = Hit + N * R;
				S.m_LandingNormal = N;
				S.m_Start = S.m_Pos;
				S.m_Vel = S.m_Up * 130;
				S.m_Duration = 0.18f + D / 650;
				S.m_Mode = CSpider::JUMP;
				S.m_Time = 0;
				break;
			}
		}
		if(Normal == vec2(0, 0) && S.m_Mode == CSpider::WALK)
		{
			S.m_Mode = CSpider::FALL;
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
			if(T >= 1)
			{
				S.m_Mode = CSpider::FALL;
				S.m_Vel = -S.m_LandingNormal * 100;
			}
		}
		else if(S.m_Mode == CSpider::HANG)
		{
			const float Drop = std::min(S.m_Rope, S.m_Time * 160);
			S.m_Pos = S.m_Anchor + vec2(std::sin(S.m_Time * 3) * Drop * 0.09f, R + Drop);
			S.m_Vel = vec2(0, 0);
			if(!Idle || S.m_Time > S.m_Duration)
			{
				S.m_Mode = random_float() < 0.5f ? CSpider::FALL : CSpider::SILK;
				S.m_Fallback = false;
				S.m_Rope = R + Drop;
				S.m_Time = 0;
			}
		}
		else
		{
			if(S.m_Spec && S.m_Mode == CSpider::FALL)
			{
				// Free view can be over empty space, with no tee to tether to.
				const vec2 Orbit = direction(S.m_Time * 1.7f) * 80;
				S.m_Vel += ((ToPlayer + Orbit) * 65 - S.m_Vel * 11) * STEP;
			}
			else
				S.m_Vel.y += 680 * STEP;
			if(S.m_Mode == CSpider::SILK)
			{
				if(S.m_Fallback)
					S.m_Anchor = Player;
				const vec2 Line = S.m_Anchor - S.m_Pos;
				const vec2 Axis = normalize(Line);
				const float Speed = Idle && !Chase ? 245.f : 720.f;
				S.m_Rope = std::max(S.m_Fallback ? 55.f : R * 0.5f, S.m_Rope - Speed * STEP);
				// A taut line limits radial separation without removing the swing.
				const float Pull = std::min(Speed, (length(Line) - S.m_Rope) / STEP);
				S.m_Vel += Axis * std::max(0.f, Pull - dot(S.m_Vel, Axis));
				if(S.m_Time > 1.6f || (S.m_Fallback && S.m_Search <= 0))
				{
					S.m_Search = 0.3f;
					if(!Cast(false))
						S.m_Mode = CSpider::FALL;
				}
			}
			if(length(S.m_Vel) > 780)
				S.m_Vel = normalize(S.m_Vel) * 780;
			S.m_Pos += S.m_Vel * STEP;
			if(S.m_Mode == CSpider::FALL && S.m_Time > 0.24f && S.m_Search <= 0)
			{
				S.m_Search = 0.3f;
				Cast(false);
			}
		}
		Normal = Contact(Collision(), S.m_Pos, R);
		if(Normal != vec2(0, 0))
		{
			S.m_Dir = dot(Tangent(Normal), ToPlayer) < 0 ? -1 : 1;
			S.m_Mode = CSpider::WALK;
			S.m_Time = 0;
			S.m_Cooldown = 0.4f;
			if(Normal.y > 0.95f && Idle)
				S.m_Decision = random_float(0.35f, 0.8f);
			else if(S.m_Decision < 0)
				S.m_Decision = random_float(0.25f, 0.55f);
			S.m_Squash = 1;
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
	const float Advance = S.m_Rest > 0 ? 0.007f : std::clamp(length(S.m_Vel) * STEP / (21 * K), 0.025f, 0.18f);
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
		S.m_aFeet[i] = mix(S.m_aLift[i], S.m_aGoal[i], T * T * (3 - 2 * T)) + S.m_Up * ((S.m_Rest > 0 ? 5 : 18) * K * T * (1 - T));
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

	if(S.m_Mode == CSpider::HANG || S.m_Mode == CSpider::SILK)
	{
		const vec2 End = S.m_Anchor;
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
