/*
ExteraOcean Desktop: ghost mode. See og_ghost.h.
*/
#include "oceangram/og_ghost.h"

#include "oceangram/og_config.h"

#include <rpl/variable.h>

#include <array>

namespace Oceangram::Ghost {
namespace {

[[nodiscard]] QString Key(Part part) {
	switch (part) {
	case Part::ReadReceipts: return u"ghost/read"_q;
	case Part::Typing: return u"ghost/typing"_q;
	case Part::Online: return u"ghost/online"_q;
	case Part::Stories: return u"ghost/stories"_q;
	}
	return QString();
}

struct State {
	State() {
		enabled = Config::Bool(u"ghost/enabled"_q, false);
		for (auto i = 0; i != int(parts.size()); ++i) {
			parts[i] = Config::Bool(Key(Part(i)), true);
		}
	}

	rpl::variable<bool> enabled;
	std::array<bool, 4> parts = {};
};

// Read on every typing / reading check: kept in memory, not in the ini.
[[nodiscard]] State &Current() {
	static auto result = State();
	return result;
}

} // namespace

bool Enabled() {
	return Current().enabled.current();
}

void SetEnabled(bool enabled) {
	Current().enabled = enabled;
	Config::SetBool(u"ghost/enabled"_q, enabled);
}

bool PartEnabled(Part part) {
	return Current().parts[int(part)];
}

void SetPartEnabled(Part part, bool enabled) {
	Current().parts[int(part)] = enabled;
	Config::SetBool(Key(part), enabled);
}

bool Hides(Part part) {
	return Enabled() && PartEnabled(part);
}

rpl::producer<bool> EnabledValue() {
	return Current().enabled.value();
}

} // namespace Oceangram::Ghost
