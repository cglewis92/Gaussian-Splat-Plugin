#include "WorldLabsSplatShadowShaders.h"

IMPLEMENT_GLOBAL_SHADER(FWorldLabsSplatShadowVS, "/Plugin/WorldLabsSplat/WorldLabsSplatShadow.usf", "MainVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FWorldLabsSplatShadowPS, "/Plugin/WorldLabsSplat/WorldLabsSplatShadow.usf", "MainPS", SF_Pixel);
