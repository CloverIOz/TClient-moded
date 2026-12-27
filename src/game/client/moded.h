#ifndef GAME_CLIENT_MODED_H
#define GAME_CLIENT_MODED_H
#include <base/vmath.h>
#include <cstdint>
class CGameClient;
class CUIRect;
namespace Moded
{
void Update(CGameClient &Game);
void DrawLimit(CGameClient &Game);
void Shutdown();
extern bool g_Fog;
extern vec2 g_Center;
extern vec2 g_Half;
inline bool Visible(vec2 Pos, float Margin = 0.0f)
{
	return !g_Fog || (absolute(Pos.x - g_Center.x) <= g_Half.x + Margin && absolute(Pos.y - g_Center.y) <= g_Half.y + Margin);
}
bool AllowParticle();
float Animate(const void *pId, int Channel, bool Target, int Ms);
float Reveal(int &Previous, int Current, int64_t &Start, int Duration);
const char *Description(const void *pId);
}
#endif
