import sys
sys.path.insert(0, r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad")
from fixlib import FixFile
from portlib import LIB
S = FixFile(LIB + "client/cf_session.cpp")
S.rep("""        // Draw distance (owner thread writes) and Firestorm's arrival ramp
        // of AgentUpdate.Far (send_agent_update in llviewermessage.cpp).
        std::atomic<F32>         drawDistance{ 128.f };
""", """        // The renderer's draw distance (cf_set_draw_distance, any thread), applied on the main loop as the
        // RenderFarClip setting (its listener, handleRenderFarClipChanged, sets gAgentCamera.mDrawDistance).
        // < 0: none pending.
        std::atomic<F32>         pendingDrawDistance{ -1.f };
""")
S.rep("""        // handleRenderFarClipChanged(): RenderFarClip -> gAgentCamera.mDrawDistance (cf_set_draw_distance).
        gAgentCamera.mDrawDistance = drawDistance.load();
""", """        // cf_set_draw_distance(): the renderer changed the draw distance; it is the RenderFarClip setting (saved, and
        // its listener handleRenderFarClipChanged() sets gAgentCamera.mDrawDistance), as the preferences change it.
        const F32 pending_draw_distance = pendingDrawDistance.exchange(-1.f);
        if (pending_draw_distance > 0.f)
        {
            gSavedSettings.setF32("RenderFarClip", pending_draw_distance);
        }
""")
S.rep("""        mImpl->drawDistance.store(std::clamp(metres, 32.f, 1024.f));""",
      """        mImpl->pendingDrawDistance.store(std::clamp(metres, 32.f, 1024.f));""")
S.rep("""        Region* region = addRegion(handle, sim, width, true);
        region->seedCap = seed;
""", """        // llstartup.cpp STATE_WORLD_INIT: gAgentCamera.init(); (libcrystalfrost: once, at the library's init) reads the
        // draw distance; per login here, so a change made before logging in applies.
        gAgentCamera.mDrawDistance = gSavedSettings.getF32("RenderFarClip");
        Region* region = addRegion(handle, sim, width, true);
        region->seedCap = seed;
""")
S.save()
print("ok")
