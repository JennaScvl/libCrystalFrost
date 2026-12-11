/*
 * libcrystalfrost - the settings the renderer applies (see cf_settings_bridge.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_settings_bridge.h"

#include "cf_event_queue.h"
#include "cf_json.h"
#include "cf_mpsc.h"
#include "cf_prefs_unwired.h"
#include "libcrystalfrost.h"
#include "llviewercontrol.h"

#include <boost/signals2.hpp>
#include <set>
#include <vector>

namespace cf::settings_bridge
{
    namespace
    {
        // Claimed (Unity's main thread), not yet connected: a lock-free hand-off, so the claim never waits on the
        // main loop.
        cf::MpscList<std::string>                        sPending;
        std::set<std::string>                            sClaimed;   // main loop only
        std::vector<boost::signals2::scoped_connection>  sConnections;

        LLControlVariable* findControl(const std::string& name)
        {
            if (LLControlVariable* control = gSavedSettings.getControl(name).get())
            {
                return control;
            }
            return gSavedPerAccountSettings.getControl(name).get();
        }

        void send(const std::string& name, const LLSD& value)
        {
            events().push(CF_EVENT_SETTING_CHANGED, 0, name, to_json(LLSD().with("value", value)));
        }
    }

    void claim(const char* const* names, int count)
    {
        if (!names || count <= 0)
        {
            return;
        }
        for (int i = 0; i < count; ++i)
        {
            if (names[i] && *names[i])
            {
                sPending.push(std::string(names[i]));
            }
        }
    }

    void tick()
    {
        sPending.drain([](std::string& name)
        {
            if (sClaimed.count(name))
            {
                return;
            }
            LLControlVariable* control = findControl(name);
            if (!control)
            {
                LL_WARNS("libcrystalfrost") << "The renderer claimed an unknown setting: " << name << LL_ENDL;
                return;
            }
            sClaimed.insert(name);
            cf::prefs::setRendererClaimed(name);
            sConnections.emplace_back(control->getSignal()->connect(
                [name](LLControlVariable*, const LLSD& new_value, const LLSD&) { send(name, new_value); }));
            send(name, control->getValue());
        });
    }

    bool isClaimed(const std::string& name)
    {
        return sClaimed.count(name) != 0;
    }

    void cleanup()
    {
        sConnections.clear();
        sClaimed.clear();
        cf::prefs::clearRendererClaimed();
        sPending.drain([](std::string&) {});
    }
}
