#pragma once
// The tables of VISE's core (MIT, (c) 2026 letilav0) as its own headers have them: only their C part. The C++ part behind it belongs to that core.
#include <stddef.h>
#include <stdint.h>

#include "vise_abi.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wbuiltin-macro-redefined"
#pragma push_macro("__cplusplus")
#undef __cplusplus
#include "../../ref/vise/core/include/vise/item_catalog.hpp"
#include "../../ref/vise/core/include/vise/modshop_tables.hpp"
#include "../../ref/vise/core/include/vise/shop_catalog.hpp"
#include "../../ref/vise/core/include/vise/spawn_intercept.hpp"
#include "../../ref/vise/core/include/vise/timecycle.hpp"
#include "../../ref/vise/core/include/vise/vehicle_durability.hpp"
#include "../../ref/vise/core/include/vise/weapon_register.hpp"
#include "../../ref/vise/core/include/vise/weapon_tuning.hpp"
#include "../../ref/vise/sdk/include/vise_story_script.h"
#pragma pop_macro("__cplusplus")
#pragma clang diagnostic pop
