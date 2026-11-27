#include "mod/ChatHeadsMod.h"

#include <ll/api/mod/RegisterHelper.h>

namespace chatheads {

struct ModEntry {
    bool load() { return ChatHeadsMod::instance().load(); }
    bool enable() { return ChatHeadsMod::instance().enable(); }
    bool disable() { return ChatHeadsMod::instance().disable(); }
};

ModEntry entry;

} // namespace chatheads

LL_REGISTER_MOD(chatheads::ModEntry, chatheads::entry)
