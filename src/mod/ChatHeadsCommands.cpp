#include "mod/ChatHeadsCommands.h"

#include "mod/ChatHeadsMod.h"

#include <string>

#include <ll/api/command/CommandHandle.h>
#include <ll/api/command/CommandRegistrar.h>

#include <mc/server/commands/CommandOrigin.h>
#include <mc/server/commands/CommandOutput.h>
#include <mc/server/commands/CommandPermissionLevel.h>

namespace chatheads {

struct ChatHeadsBoolParam {
    bool value;
};
struct ChatHeadsFloatParam {
    float value;
};

namespace {
char const* onOff(bool v) { return v ? "on" : "off"; }

} // namespace

void registerChatHeadsCommands(std::weak_ptr<ll::mod::Mod> weakMod) {
    auto& registrar = ll::command::CommandRegistrar::getClientInstance();
    auto& cmd       = registrar.getOrCreateCommand(
        "chatheads",
        "ChatHeads: player heads next to chat messages (via JavaChat)",
        CommandPermissionLevel::Any,
        CommandFlagValue::NotCheat,
        weakMod
    );
    auto& mod = ChatHeadsMod::instance();

    cmd.overload(weakMod).execute([&mod](CommandOrigin const&, CommandOutput& out) {
        out.success("{}", mod.describeHelp());
    });
    cmd.overload(weakMod).text("help").execute([&mod](CommandOrigin const&, CommandOutput& out) {
        out.success("{}", mod.describeHelp());
    });
    cmd.overload(weakMod).text("status").execute([&mod](CommandOrigin const&, CommandOutput& out) {
        out.success("{}", mod.describeStatus());
    });
    cmd.overload(weakMod).text("toggle").execute([&mod](CommandOrigin const&, CommandOutput& out) {
        out.success("ChatHeads: {}", mod.toggleEnabled() ? "enabled" : "disabled");
    });
    cmd.overload(weakMod).text("reload").execute([&mod](CommandOrigin const&, CommandOutput& out) {
        std::string msg;
        if (mod.reloadConfig(msg)) out.success("{}", msg);
        else out.error("{}", msg);
    });
    cmd.overload(weakMod).text("clear").execute([&mod](CommandOrigin const&, CommandOutput& out) {
        mod.clearCache();
        out.success("ChatHeads: face cache cleared");
    });
    for (char const* m : {"auto", "texture", "pixels"}) {
        std::string mode = m;
        cmd.overload(weakMod).text("mode").text(mode).execute([&mod, mode](CommandOrigin const&, CommandOutput& out) {
            out.success("ChatHeads: mode = {}", mod.setRenderMode(mode));
        });
    }
    cmd.overload<ChatHeadsBoolParam>(weakMod).text("hat").required("value").execute(
        [&mod](CommandOrigin const&, CommandOutput& out, ChatHeadsBoolParam const& p) {
            mod.setHatLayer(p.value);
            out.success("ChatHeads: hat layer {}", onOff(p.value));
        }
    );
    cmd.overload<ChatHeadsBoolParam>(weakMod).text("scan").required("value").execute(
        [&mod](CommandOrigin const&, CommandOutput& out, ChatHeadsBoolParam const& p) {
            mod.setScanText(p.value);
            out.success("ChatHeads: name detection in text {}", onOff(p.value));
        }
    );
    cmd.overload<ChatHeadsBoolParam>(weakMod).text("system").required("value").execute(
        [&mod](CommandOrigin const&, CommandOutput& out, ChatHeadsBoolParam const& p) {
            mod.setScanSystemMessages(p.value);
            out.success("ChatHeads: system message detection {}", onOff(p.value));
        }
    );
    cmd.overload<ChatHeadsFloatParam>(weakMod).text("size").required("value").execute(
        [&mod](CommandOrigin const&, CommandOutput& out, ChatHeadsFloatParam const& p) {
            out.success("ChatHeads: head size = {:.0f}", mod.setHeadSize(p.value));
        }
    );
}

} // namespace chatheads
