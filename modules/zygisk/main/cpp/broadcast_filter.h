#pragma once

#include <string_view>

bool hide_broadcast_action(std::string_view action);
// Actions that start a component.  No app but the ROM's own handles these.
bool hide_component_action(std::string_view action);
