#pragma once
#include <stdint.h>

namespace vp {

struct SceneGame { uint64_t run, methods; };
void scenes_install(const SceneGame& game);

enum class SceneDo { Start, Started, Playing, Loaded, Place, Bind, SetBool, GetBool, SetFloat, GetFloat, SetInt, GetInt, SetHash, GetHash, State, Handle, Count };
bool scene_do(uint64_t object, SceneDo what, const uint64_t* args, int count, uint64_t result[2]);

}
