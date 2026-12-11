# exec'd by prefs_port.py with C = FixFile(port/llfloaterpreference.cpp): the hand cuts in the functions the floater
# needs (protected from the auto stubs).
C.cut_line("LLLogChat::getInstance()->setSaveHistorySignal(boost::bind(&LLFloaterPreference::onLogChatHistorySaved, this));", "CHATLOG")
C.rep("    mDeleteTranscriptsBtn->setEnabled(LLLogChat::transcriptFilesExist());",
      "    // CF-PORT-NEXT(CHATLOG): LLLogChat::transcriptFilesExist() (no chat transcripts are kept yet)\n"
      "    mDeleteTranscriptsBtn->setEnabled(false);")
C.cut_line("gViewerWindow->requestResolutionUpdate(); // for UIScaleFactor", "UI-SCALE")
C.cut_line("LLViewerMedia::getInstance()->setProxyConfig(proxy_enable, proxy_address, proxy_port);", "MEDIA")
for _ in range(2):
    C.comment_out("    LLHandle<LLFloaterPathfindingConsole> pathfindingConsoleHandle = LLFloaterPathfindingConsole::getInstanceHandle();",
                  "        pPathfindingConsole->onRegionBoundaryCross();\n    }", "PATHFINDING",
                  "the pathfinding console (not ported) reloads its navmesh")
C.cut_line("LLPresetsManager::getInstance()->triggerChangeSignal();", "PRESETS", 2)
C.cut_line("LLPresetsManager::getInstance()->createMissingDefault(PRESETS_CAMERA);", "PRESETS")
C.cut_line("LLPresetsManager::getInstance()->createMissingDefault(PRESETS_GRAPHIC);", "PRESETS")
C.cut_line("FSPanelLogin::setAlwaysRefresh(true);", "UI")
C.cut_line("FSPanelLogin::setAlwaysRefresh(false);", "UI")
C.cut_line("FSPanelLogin::updateLocationSelectorsVisibility();", "UI")
C.cut_line("LLFeatureManager::getInstance()->applyRecommendedSettings();", "GL", 2)
C.cut_line('gCrashSettings.saveToFile(gSavedSettings.getString("CrashSettingsFile"), false);', "MISC")
C.rep("    if (gPipeline.canUseAntiAliasing())",
      "    if (true)   // CF-PORT-NEXT(GL): gPipeline.canUseAntiAliasing() (Unity renders; the setting is stored)")
C.rep('    getChildView("block_list")->setEnabled(LLLoginInstance::getInstance()->authSuccess());',
      '    // libcrystalfrost: LLLoginInstance::getInstance()->authSuccess() (the login is the session\'s)\n'
      '    getChildView("block_list")->setEnabled(gAgent.getID().notNull());')
C.comment_out("class LLKeybindingHandler: public LLCommandHandler", "LLKeybindingHandler gKeybindHandler;", "SLURL",
              "the secondlife:///app/keybinding handler (LLCommandHandler dispatch is not ported)")
C.rep("        bool show_favorites_at_login = FSPanelLogin::getShowFavorites();",
      "        // CF-PORT-NEXT(UI): FSPanelLogin::getShowFavorites() (the login panel is Unity's); its setting, verbatim\n"
      "        bool show_favorites_at_login = gSavedPerAccountSettings.getBOOL(\"ShowFavoritesOnLogin\");")
C.rep("        bool growl_enabled = gSavedSettings.getBOOL(\"FSEnableGrowl\") && GrowlManager::isUsable();",
      "        // CF-PORT-NEXT(GROWL): GrowlManager::isUsable() (desktop notifications are not ported)\n"
      "        bool growl_enabled = false;")
C.rep("        getChild<LLCheckBoxCtrl>(\"notify_growl_checkbox\")->setEnabled(GrowlManager::isUsable());",
      "        getChild<LLCheckBoxCtrl>(\"notify_growl_checkbox\")->setEnabled(false);   // CF-PORT-NEXT(GROWL)")
C.cut_line("LLPresetsManager::instance().setIsLoadingPreset(true); // <FS:Ansariel> Graphic preset controls independent from XUI", "PRESETS")
C.cut_line("LLPresetsManager::instance().setIsLoadingPreset(false); // <FS:Ansariel> Graphic preset controls indepentent from XUI", "PRESETS")
# libcrystalfrost: draw the controls nothing applies in red (the user's choice, 2026-11-21)
C.rep('#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n',
      '#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n#include "cf_prefs_unwired.h"     // libcrystalfrost: unwired preferences are drawn red\n', 1)
C.rep('''#if LL_SDL2
    childSetVisible("use_ime", true);
#endif
    // </FS:Zi>

    return true;
}''', '''#if LL_SDL2
    childSetVisible("use_ime", true);
#endif
    // </FS:Zi>

    // libcrystalfrost: the controls of settings that nothing applies here are drawn red (cf_prefs_unwired.h)
    cf::prefs::markUnwired(this);

    return true;
}''')
