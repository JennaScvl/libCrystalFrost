# exec'd by ctl_port.py with C = FixFile(port/llviewercontrol.cpp): hand cuts in the handlers that are wired.
C.rep("    LLWorld::getInstance()->setLandFarClip(draw_distance);\n",
      "    // CF-CUT(WATER): LLWorld::getInstance()->setLandFarClip(draw_distance); (only resizes Firestorm's edge water\n"
      "    //               objects; the renderer draws its own water to its far clip)\n")
C.comment_out("        const char* transform_suffixes[] = {",
              "                setting_setup_signal_listener(gSavedSettings, transform_setting_name, handleLocalTerrainChanged);\n            }\n        }",
              "TERRAIN", "the local terrain asset / transform listeners (LLTerrainMaterials, local terrain debug, is not ported)")
C.cut_line('setting_setup_signal_listener(gSavedSettings, "PlainTextChatHistory", FSFloaterIM::handleChatHistoryStyleChanged);', "IM")
C.cut_line('setting_setup_signal_listener(gSavedSettings, "ChatFontSize", FSFloaterIM::handleChatHistoryStyleChanged);', "IM")
C.cut_line('setting_setup_signal_listener(gSavedSettings, "FSHudTextFadeDistance", LLHUDText::onFadeSettingsChanged);', "HUDTEXT")
C.cut_line('setting_setup_signal_listener(gSavedSettings, "FSHudTextFadeRange", LLHUDText::onFadeSettingsChanged);', "HUDTEXT")
