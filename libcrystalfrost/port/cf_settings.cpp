/*
 * libcrystalfrost - Firestorm's settings (gSavedSettings, gSavedPerAccountSettings) for the ported code.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "cf_settings.h"
#include "lluicolor.h"
#include "lluicolortable.h"

#include "llcontrol.h"
#include "lldir.h"
#include "llsdjson.h"

#include <boost/json.hpp>

// llviewercontrol.cpp
LLControlGroup gSavedSettings("Global");
LLControlGroup gSavedPerAccountSettings("PerAccount");
LLControlGroup gWarningSettings("Warnings"); // persists ignored dialogs/warnings

// llmodelpreview.cpp: only used to name uploaded models' LOD files, which
// libcrystalfrost never uploads.
std::string stripSuffix(std::string name)
{
    return name;
}

// llappviewer.cpp, verbatim
bool tempSetControl(const std::string& name, const std::string& value)
{
    std::string name_part;
    std::string group_part;
    LLControlVariable* control = NULL;

    // Name can be further split into ControlGroup.Name, with the default control group being Global
    size_t pos = name.find('.');
    if (pos != std::string::npos)
    {
        group_part = name.substr(0, pos);
        name_part = name.substr(pos+1);
        LL_INFOS() << "Setting " << group_part << "." << name_part << " to " << value << LL_ENDL;
        auto g = LLControlGroup::getInstance(group_part);
        if (g) control = g->getControl(name_part);
    }
    else
    {
        LL_INFOS() << "Setting Global." << name << " to " << value << LL_ENDL;
        control = gSavedSettings.getControl(name);
    }

    if (control)
    {
        control->setValue(value, false);
        return true;
    }
    return false;
}

namespace cf
{
    namespace settings
    {
        namespace
        {
            // One file of app_settings/settings_files.xml's "Default" group (path_index 2, LL_PATH_APP_SETTINGS):
            // set_defaults = true, persistent, no error for missing comments (LLAppViewer::loadSettingsFromDirectory:
            // error_when_no_comment = !set_defaults && location_key != "User").
            // llappviewer.cpp LLAppViewer::loadSettingsFromDirectory() for the "Session" and "UserSession" groups
            // of app_settings/settings_files.xml (path_index 2, LL_PATH_APP_SETTINGS; persistent="false"): the
            // file named by SessionSettingsFile / UserSessionSettingsFile into the "Global" / "PerAccount" group.
            void loadSettingsFromDirectory(const std::string& location_key, const std::string& data_dir, bool set_defaults)
            {
                const bool session = location_key == "Session";
                LLControlGroup& settings_group = session ? gSavedSettings : gSavedPerAccountSettings;
                const std::string file_name_setting = session ? "SessionSettingsFile" : "UserSessionSettingsFile";

                std::string full_settings_path;
                // try to find filename stored in file_name_setting control
                full_settings_path = gSavedSettings.getString(file_name_setting);
                if (full_settings_path.empty())
                {
                    return;
                }
                else if (!gDirUtilp->fileExists(full_settings_path))
                {
                    // search in default path
                    full_settings_path = gDirUtilp->add(gDirUtilp->add(data_dir, "app_settings"), full_settings_path);
                }

                // Be softer for files in the user's folders, user can't just reinstall those
                bool error_when_no_comment = !set_defaults && location_key != "User";

                if(settings_group.loadFromFile(full_settings_path, set_defaults, false, error_when_no_comment))
                {   // success!
                    LL_INFOS("Settings") << "Loaded settings file " << full_settings_path << LL_ENDL;
                }
                else
                {   // failed to load
                    // only complain if we actually have a filename at this point
                    if (!full_settings_path.empty())
                    {
                        LL_INFOS("Settings") << "Cannot load " << full_settings_path << " - No settings found." << LL_ENDL;
                    }
                }
            }

            // llappviewer.cpp LLAppViewer::loadSettingsFromDirectory("User"): app_settings/settings_files.xml's "User"
            // group (path_index 1, LL_PATH_USER_SETTINGS; set_defaults false, persistent): "Global" from
            // ClientSettingsFile, "Warnings" from ignorable_dialogs.xml (there is no WarningSettingsFile control, so
            // the file's own name). CF-CUT(MISC): "CrashSettings" (the crash reporter's settings).
            void loadUserSettings()
            {
                struct UserFile { LLControlGroup* group; const char* file_name_setting; const char* file_name; };
                const UserFile files[] = {
                    { &gSavedSettings, "ClientSettingsFile", "settings.xml" },
                    { &gWarningSettings, nullptr, "ignorable_dialogs.xml" },
                };
                for (const UserFile& file : files)
                {
                    std::string full_settings_path;
                    if (file.file_name_setting && gSavedSettings.controlExists(file.file_name_setting))
                    {
                        // try to find filename stored in file_name_setting control
                        full_settings_path = gSavedSettings.getString(file.file_name_setting);
                        if (full_settings_path.empty())
                        {
                            continue;
                        }
                        else if (!gDirUtilp->fileExists(full_settings_path))
                        {
                            // search in default path
                            full_settings_path = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, full_settings_path);
                        }
                    }
                    else
                    {
                        // by default, use specified file name
                        full_settings_path = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, file.file_name);
                    }

                    // Be softer for files in the user's folders, user can't just reinstall those
                    bool error_when_no_comment = false;

                    if(file.group->loadFromFile(full_settings_path, false, true, error_when_no_comment))
                    {   // success!
                        LL_INFOS("Settings") << "Loaded settings file " << full_settings_path << LL_ENDL;
                    }
                    else
                    {   // failed to load
                        // only complain if we actually have a filename at this point
                        if (!full_settings_path.empty())
                        {
                            LL_INFOS("Settings") << "Cannot load " << full_settings_path << " - No settings found." << LL_ENDL;
                        }
                    }
                }
            }

            bool load_defaults(LLControlGroup& group, const std::string& data_dir, const std::string& file_name)
            {
                const std::string path = gDirUtilp->add(gDirUtilp->add(data_dir, "app_settings"), file_name);
                const U32 loaded = group.loadFromFile(path, true, true, false);
                if (loaded == 0)
                {
                    // Both files are required="true" in settings_files.xml.
                    LL_WARNS("libcrystalfrost") << "Could not load Firestorm settings from " << path << LL_ENDL;
                    return false;
                }
                LL_INFOS("libcrystalfrost") << "Loaded " << loaded << " Firestorm settings from " << file_name << LL_ENDL;
                return true;
            }
        }

        // libcrystalfrost: Crystal Frost's generated settings tables: { name, type, default, comment, saved }
        struct GeneratedSetting
        {
            const char* name;
            char type;      // 'b' BOOL, 'i' S32, 'f' F32
            F32 value;
            const char* comment;
            bool persisted; // false: set by the renderer (to enable the tab's controls)
        };

        template <size_t N>
        void declare_generated_settings(const GeneratedSetting (&entries)[N])
        {
            for (const GeneratedSetting& e : entries)
            {
                std::string comment = std::string("Crystal Frost: ") + e.comment;
                LLControlVariable::ePersist persist = e.persisted ? LLControlVariable::PERSIST_NONDFT : LLControlVariable::PERSIST_NO;
                switch (e.type)
                {
                case 'b': gSavedSettings.declareBOOL(e.name, e.value != 0.f, comment, persist); break;
                case 'i': gSavedSettings.declareS32(e.name, (S32)e.value, comment, persist); break;
                default:  gSavedSettings.declareF32(e.name, e.value, comment, persist); break;
                }
            }
        }

        // libcrystalfrost: Crystal Frost's ray tracing settings (Preferences > Graphics > Ray Tracing,
        // panel_preferences_raytracing.xml). Not Firestorm's: the renderer maps them onto HDRP's hardware ray tracing
        // (RayTracingBridge.cs) and claims them. The table is generated with the tab (tools/menu_port/rt_panel_gen.py).
        // Persisted like the others (only when changed from the default), but for those the renderer sets to enable the
        // tab's controls: CFRayTracingSupported, CFRayTracingActive and the *Edit settings.
        void declare_ray_tracing_settings()
        {
            static const GeneratedSetting entries[] =
            {
#include "cf_settings_raytracing.inc"
            };
            declare_generated_settings(entries);
        }

        // libcrystalfrost: Crystal Frost's water settings (Preferences > Graphics > Water, panel_preferences_water.xml):
        // the water system (Firestorm's, HDRP's Water System or KWS) and each one's quality and feature controls. Not
        // Firestorm's: the renderer claims and applies them (WaterBridge.cs). Generated with the tab
        // (tools/menu_port/water_panel_gen.py). Not saved: the CFWater*Edit settings the renderer sets to enable the
        // tab's controls.
        void declare_water_settings()
        {
            static const GeneratedSetting entries[] =
            {
#include "cf_settings_water.inc"
            };
            declare_generated_settings(entries);
        }

        bool load(const std::string& data_dir, const std::string& overrides)
        {
            // LLAppViewer::loadSettingsFromDirectory("Default"), in settings_files.xml's order: "Global"
            // (settings.xml), then "PerAccount" (settings_per_account.xml). settings_install.xml (optional) is not
            // shipped; the crash, warnings and quick-preferences groups belong to the UI.
            if (!(load_defaults(gSavedSettings, data_dir, "settings.xml")
                && load_defaults(gSavedPerAccountSettings, data_dir, "settings_per_account.xml")
                && load_defaults(gWarningSettings, data_dir, "ignorable_dialogs.xml")))
            {
                return false;
            }

            // Crystal Frost's own settings (not in Firestorm's settings.xml), declared before the user's saved values
            // load so those apply. Saved like Firestorm's (only when changed from the default).
            gSavedSettings.declareBOOL("CFAntiIdle", true,
                "Crystal Frost: never set Away automatically after idling (AFKTimeout is ignored while on; RLVa @allowidle still applies)",
                LLControlVariable::PERSIST_NONDFT);

            // libcrystalfrost: Crystal Frost's own settings (not Firestorm's), declared before the user's saved values
            // load so those apply to them like any other. The renderer claims and honours them.
            gSavedSettings.declareBOOL("CFNotificationBlur", true,
                "Blur what lies behind the notification windows (script dialogs, toasts, alerts) and behind a modal "
                "alert's dimmed screen.", LLControlVariable::PERSIST_NONDFT);
            gSavedSettings.declareString("CFWindowStates", "{}",
                "Crystal Frost: the renderer's windows (open, position, size), a JSON object keyed by window id",
                LLControlVariable::PERSIST_NONDFT);
            gSavedSettings.declareString("CFExportAllowedCreators", "",
                "Crystal Frost: creator keys (comma separated) whose objects /exportavatar may export besides your own; "
                "set by /exportavatar <keys>", LLControlVariable::PERSIST_NONDFT);
            gSavedSettings.declareBOOL("CFBuildShowAllValues", false,
                "Crystal Frost (debugging): the build floater shows the values of every selected object, also those you "
                "may not modify (Killer Frost clears them). Display only: editing still follows the permissions.",
                LLControlVariable::PERSIST_NONDFT);
            declare_ray_tracing_settings();
            declare_water_settings();

            // Killer Frost's own pages and grid list instead of Firestorm's (moonbunny.foo/KillerFrost/), as new
            // defaults: Firestorm's settings.xml is left as it is, and a value the user changed still loads over them.
            // The help router there serves a page per Firestorm help topic ([TOPIC]) and its general help otherwise.
            {
                const std::string site = "https://moonbunny.foo/KillerFrost";
                const std::pair<const char*, std::string> killer_frost_urls[] = {
                    { "GridListDownloadURL", site + "/grids.xml" },
                    { "FSGridBuilderURL",    site + "/grid-builder/" },
                    { "HelpURLFormat",       site + "/help/?topic=[TOPIC]" },
                    { "HowToHelpURL",        site + "/help/" },
                    { "ReportBugURL",        site + "/report-bug/?environment=[ENVIRONMENT]" },
                };
                for (const auto& url : killer_frost_urls)
                {
                    if (LLControlVariable* control = gSavedSettings.getControl(url.first))
                    {
                        control->setDefaultValue(LLSD(url.second));
                    }
                }
            }

            // - set procedural settings
            // Note: can't use LL_PATH_PER_SL_ACCOUNT for any of these since we haven't logged in yet
            gSavedSettings.setString("ClientSettingsFile", gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "settings.xml"));
            // CF-CUT(MISC): CrashSettingsFile (the crash reporter's settings)

            // - load overrides from user_settings
            loadUserSettings();

            // llappviewer.cpp LLAppViewer::initConfiguration(), verbatim from here (but for the cuts)
            if (gSavedSettings.getBOOL("FirstRunThisInstall"))
            {
                // Set firstrun flag to indicate that some further init actiona should be taken
                // like determining screen DPI value and so on
                // CF-CUT(MISC): mIsFirstRun = true; (the screen DPI is the renderer's)

                // <FS>
                if (gSavedSettings.getString("SessionSettingsFile").empty())
                {
                    gSavedSettings.setString("SessionSettingsFile", "settings_firestorm.xml");
                }
                // </FS>


                gSavedSettings.setBOOL("FirstRunThisInstall", false);
            }

            //WS: Set the usersessionsettingsfile to the account_SessionSettingsFile file. This allows settings_per_accounts to be per session.
            if(!gSavedSettings.getString("SessionSettingsFile").empty())
            {
                if(gSavedSettings.getString("UserSessionSettingsFile").empty())
                    gSavedSettings.setString("UserSessionSettingsFile","account_" + gSavedSettings.getString("SessionSettingsFile"));
            }
            else
            {
                gSavedSettings.setString("UserSessionSettingsFile","");
            }

            // CF-CUT(MISC): the --sessionsettings / --usersessionsettings command line options
            loadSettingsFromDirectory("Session", data_dir, true); // AO The session file turns into the new defaults
            loadSettingsFromDirectory("UserSession", data_dir, false);

            // <FS:AO> Re-read user settings again. This is a Firestorm hack to get user settings to override modes
            //Todo, find a cleaner way of doing this via the various set_default arguments.
            loadUserSettings();

            // - apply command line settings
            // libcrystalfrost: cf_config.settings_overrides stands in for the command line's --set pairs
            if (!overrides.empty())
            {
                LLSD set_values;
                boost::system::error_code ec;
                boost::json::value json = boost::json::parse(overrides, ec);
                if (!ec)
                {
                    set_values = LlsdFromJson(json);
                }
                if (!set_values.isMap())
                {
                    LL_WARNS() << "Invalid settings overrides (a JSON object of names and values): " << overrides << LL_ENDL;
                }
                else
                {
                    for (LLSD::map_const_iterator itr = set_values.beginMap(); itr != set_values.endMap(); ++itr)
                    {
                        const std::string& name = itr->first;
                        const std::string value = itr->second.asString();
                        // libcrystalfrost (the user's choice, 2026-11-21): the overrides are saved like any change, so they
                        // are set as saved values (tempSetControl() sets the command line's unsaved ones).
                        LLControlVariable* control = gSavedSettings.getControl(name);
                        if (control)
                        {
                            control->setValue(itr->second);
                        }
                        else if (!tempSetControl(name,value))
                        {
                            LL_WARNS() << "Failed --set " << name << ": setting name unknown." << LL_ENDL;
                        }
                    }
                }
            }
            return true;
        }
    }
}

namespace cf
{
    namespace settings
    {
        // llappviewer.cpp LLAppViewer::cleanup(), "Saving Data": the user's settings, colours and ignored dialogs.
        // libcrystalfrost: also at every logout (the library outlives sessions).
        void save()
        {
            // Must do this after all panels have been deleted because panels that have persistent rects
            // save their rects on delete.
            gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);

            if (LLUIColorTable::instanceExists())
            {
                LLUIColorTable::instance().saveUserSettings();
            }

            // CF-CUT(MISC): gCrashSettings.saveToFile(CrashSettingsFile) (the crash reporter's settings)

            std::string warnings_settings_filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "ignorable_dialogs.xml");
            gWarningSettings.saveToFile(warnings_settings_filename, true);
        }
    }
}
