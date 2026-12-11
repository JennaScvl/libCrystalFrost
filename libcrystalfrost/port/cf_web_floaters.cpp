/**
 * libcrystalfrost - see cf_web_floaters.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_web_floaters.h"

#include "cf_ui_model.h"
#include "lllogininstance.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"
#include "llweb.h"

namespace cf
{
namespace webfloaters
{
namespace
{
    // LLFloaterDestinations::postBuild's page (the FS:AW OpenSim branch included)
    std::string destinationsURL()
    {
        std::string destination_guide_url;
#ifdef OPENSIM
        if (LLGridManager::getInstance()->isInOpenSim())
        {
            if (LLLoginInstance::getInstance()->hasResponse("destination_guide_url"))
            {
                destination_guide_url = LLLoginInstance::getInstance()->getResponse("destination_guide_url").asString();
            }
        }
        else
#endif // OPENSIM
        {
            destination_guide_url = gSavedSettings.getString("DestinationGuideURL");
        }

        if (!destination_guide_url.empty())
        {
            destination_guide_url = LLWeb::expandURLSubstitutions(destination_guide_url, LLSD());
            LL_DEBUGS("WebApi") << "3 DestinationGuideURL \"" << destination_guide_url << "\"" << LL_ENDL;
        }
        // CF-PORT-NEXT(MEDIA): setErrorPageURL(GenericErrorPageURL) (the renderer's browser has no error page yet);
        // LLViewerMedia::getOpenIDCookie: the renderer's web views post the login's OpenID token themselves
        return destination_guide_url;
    }
}

bool isRendererWindow(const std::string& floater_name)
{
    return floater_name == "destinations";
}

void showWindow(const std::string& floater_name, const LLSD& key, bool toggle)
{
    LLSD m;
    m["kind"] = "floater";
    m["name"] = floater_name;
    m["toggle"] = toggle;
    if (floater_name == "destinations")
    {
        m["xui"] = "floater_destinations.xml";
        m["url"] = destinationsURL();
    }
    cf::uimodel::publish("web", m);
}
}
}
