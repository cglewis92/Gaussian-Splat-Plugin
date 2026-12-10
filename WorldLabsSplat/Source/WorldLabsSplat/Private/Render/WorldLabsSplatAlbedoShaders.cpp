#include "WorldLabsSplatAlbedoShaders.h"

IMPLEMENT_GLOBAL_SHADER(FWorldLabsSplatAlbedoVS, "/Plugin/WorldLabsSplat/WorldLabsSplatAlbedo.usf", "MainVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FWorldLabsSplatAlbedoPS, "/Plugin/WorldLabsSplat/WorldLabsSplatAlbedo.usf", "MainPS", SF_Pixel);
