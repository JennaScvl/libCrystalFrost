/**
 * libcrystalfrost seam standing in for newview/llstartup.h (LLStartUp).
 *
 * Firestorm's LLStartUp runs the login state machine (idle_startup). In
 * libcrystalfrost the session (client/cf_session.cpp) runs it: its own login flow
 * (coroutine login, seed capabilities, circuit) up to STATE_AGENT_WAIT, then
 * llstartup.cpp's post-arrival states copied verbatim (Impl::idleStartup(),
 * STATE_AGENT_WAIT .. STATE_CLEANUP -> STATE_STARTED), driven each frame
 * where LLAppViewer::idle() calls idle_startup(). The session sets:
 *   STATE_LOGIN_WAIT              at startup, after a failed login and after each logout,
 *   STATE_LOGIN_CLEANUP           at the start of a login (per-account settings),
 *   STATE_LOGIN_AUTH_INIT         while the login request is in flight,
 *   STATE_LOGIN_PROCESS_RESPONSE  when the login succeeded,
 *   STATE_WORLD_INIT              when the agent region is created,
 *   STATE_AGENT_SEND / _WAIT      when CompleteAgentMovement is sent,
 *   STATE_INVENTORY_SEND ..       as llstartup.cpp does.
 * This seam keeps Firestorm's state enum (verbatim), getStartupState() for
 * the ported code that reads it, the initial outfit and loadInitialOutfit()
 * (defined in client/cf_session.cpp, verbatim).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLSTARTUP_H
#define LL_LLSTARTUP_H

#include <string>

#include "llerror.h"
#include "llstring.h"
#include "llpointer.h"

class LLCredential;
class LLSLURL;

typedef enum {
    STATE_FIRST,                    // Initial startup
// <AW: opensim>
    STATE_FETCH_GRID_INFO,      // wait for the grid infos to load
    STATE_AUDIO_INIT,           //init audio
// </AW: opensim>
    STATE_BROWSER_INIT,             // Initialize web browser for login screen
    STATE_LOGIN_SHOW,               // Show login screen
    STATE_LOGIN_WAIT,               // Wait for user input at login screen
    STATE_LOGIN_CLEANUP,            // Get rid of login screen and start login
// <FS:Techwolf Lupindo> fsdata support
    STATE_AGENTS_WAIT,          // Wait for agents.xml to load.
// </FS:Techwolf Lupindo>
    STATE_LOGIN_AUTH_INIT,          // Start login to SL servers
    STATE_LOGIN_CURL_UNSTUCK,       // Update progress to remove "SL appears frozen" msg.
    STATE_LOGIN_PROCESS_RESPONSE,   // Check authentication reply
// <FS:Ansariel> Wait for notification confirmation
    STATE_LOGIN_CONFIRM_NOTIFICATON,
// </FS:Ansariel>
    STATE_WORLD_INIT,               // Start building the world
    STATE_MULTIMEDIA_INIT,          // Init the rest of multimedia library
    STATE_FONT_INIT,                // Load default fonts
    STATE_SEED_GRANTED_WAIT,        // Wait for seed cap grant
    STATE_SEED_CAP_GRANTED,         // Have seed cap grant
    STATE_WORLD_WAIT,               // Waiting for simulator
    STATE_AGENT_SEND,               // Connect to a region
    STATE_AGENT_WAIT,               // Wait for region
    STATE_INVENTORY_SEND,           // Do inventory transfer
    STATE_INVENTORY_CALLBACKS,      // Wait for missing system folders and register callbacks
    STATE_INVENTORY_SKEL,           // Do more inventory skeleton loading
    STATE_INVENTORY_SEND2,          // Do more inventory init after skeleton is loaded
    STATE_MISC,                     // Do more things (set bandwidth, start audio, save location, etc)
    STATE_PRECACHE,                 // Wait a bit for textures to download
    STATE_WEARABLES_WAIT,           // Wait for clothing to download
    STATE_CLEANUP,                  // Final cleanup
    STATE_STARTED                   // Up and running in-world
} EStartupState;

class LLStartUp
{
public:
    static void setStartupState( EStartupState state )
    {
        LL_INFOS("libcrystalfrost") << getStartupStateString() << " --> " << startupStateToString(state) << LL_ENDL;

        gStartupState = state;
    }
    static EStartupState getStartupState() { return gStartupState; };
    static std::string getStartupStateString() { return startupStateToString(gStartupState); };

    static std::string startupStateToString(EStartupState state)
    {
#define RTNENUM(E) case E: return #E
        switch(state){
            RTNENUM( STATE_FIRST );
            RTNENUM( STATE_BROWSER_INIT );
            RTNENUM( STATE_LOGIN_SHOW );
            RTNENUM( STATE_LOGIN_WAIT );
            RTNENUM( STATE_LOGIN_CLEANUP );
            RTNENUM( STATE_LOGIN_AUTH_INIT );
            RTNENUM( STATE_LOGIN_CURL_UNSTUCK );
            RTNENUM( STATE_LOGIN_PROCESS_RESPONSE );
            RTNENUM( STATE_WORLD_INIT );
            RTNENUM( STATE_MULTIMEDIA_INIT );
            RTNENUM( STATE_FONT_INIT );
            RTNENUM( STATE_SEED_GRANTED_WAIT );
            RTNENUM( STATE_SEED_CAP_GRANTED );
            RTNENUM( STATE_WORLD_WAIT );
            RTNENUM( STATE_AGENT_SEND );
            RTNENUM( STATE_AGENT_WAIT );
            RTNENUM( STATE_INVENTORY_SEND );
            RTNENUM(STATE_INVENTORY_CALLBACKS );
            RTNENUM( STATE_INVENTORY_SKEL );
            RTNENUM( STATE_INVENTORY_SEND2 );
            RTNENUM( STATE_MISC );
            RTNENUM( STATE_PRECACHE );
            RTNENUM( STATE_WEARABLES_WAIT );
            RTNENUM( STATE_CLEANUP );
            RTNENUM( STATE_STARTED );
            // <FS:Ansariel> Add FS-specific startup states
            RTNENUM( STATE_FETCH_GRID_INFO );
            RTNENUM( STATE_AUDIO_INIT);
            RTNENUM( STATE_AGENTS_WAIT );
            RTNENUM( STATE_LOGIN_CONFIRM_NOTIFICATON );
            // </FS:Ansariel>
        default:
            return llformat("(state #%d)", state);
        }
#undef RTNENUM
    }

    static void loadInitialOutfit( const std::string& outfit_folder_name,
                                   const std::string& gender_name );

    static std::string& getInitialOutfitName() { return sInitialOutfit; }
    static std::string& getInitialOutfitGender() { return sInitialOutfitGender; }

    static std::string getUserId();
    static void setStartSLURL(const LLSLURL& slurl);
    static LLSLURL& getStartSLURL();

private:
    static inline EStartupState gStartupState = STATE_FIRST; // Do not set directly, use LLStartup::setStartupState
    static inline std::string sInitialOutfit;
    static inline std::string sInitialOutfitGender;
};

extern LLPointer<LLCredential> gUserCredential;
extern bool gRememberPassword;
extern bool gRememberUser;

inline S32  gMaxAgentGroups = 0; // <FS:Ansariel> OpenSim legacy economy support

#endif // LL_LLSTARTUP_H
