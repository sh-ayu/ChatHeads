#pragma once

#include <memory>

namespace ll::mod {
class Mod;
}

namespace chatheads {
void registerChatHeadsCommands(std::weak_ptr<ll::mod::Mod> weakMod);
}
