// What the panel shows, as JSON for its page.
#pragma once

#include <string>

#include "net/http.h"
#include "security/access.h"
#include "storage/clip_store.h"
#include "storage/journal.h"
#include "watch/guard.h"
#include "watch/pairing_desk.h"

namespace vigil::panel {

// What was found in the last analysed picture, short enough for a header.
std::string detectionsView(const watch::Guard& guard);
std::string statusView(const watch::Guard& guard, const storage::ClipStore& clips, const watch::PairingDesk& pairing);
// The history of movement and where it was.
std::string activityView(const watch::Guard& guard);
std::string clipsView(const storage::ClipStore& clips);
std::string journalView(const storage::Journal& journal);
std::string sessionsView(const security::AccessControl& access, const security::Session& current);
std::string pairingView(const watch::PairingDesk& pairing);

// Changes the settings named in a form. False, and nothing changes, when one of the values makes no sense.
bool applyForm(const net::Fields& form, storage::Settings& settings);

}  // namespace vigil::panel
