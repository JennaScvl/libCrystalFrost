"""Idempotent: wire the ported environment (env_port.py) into the session and the ported classes, in Firestorm's
call order (llstartup, llviewerdisplay, llviewermessage, llagent, llviewerparcelmgr, llface, llviewerobject)."""
import sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile
from portlib import LIB


def once(F, marker, a, b, n=1):
    if marker not in F.s:
        F.rep(a, b, n)


# -- the sky objects (LLViewerObject::createObject)
O = FixFile(LIB + "port/llviewerobject.cpp")
once(O, '#include "llvosky.h"\n', '// CF-CUT(MISC): #include "llvosky.h" (not rendered yet)', '#include "llvosky.h"')
once(O, '#include "llvowlsky.h"\n', '// CF-CUT(MISC): #include "llvowlsky.h" (not rendered yet)', '#include "llvowlsky.h"')
once(O, "res = new LLVOSky(id, pcode, regionp); break;",
     "      // CF-CUT(MISC): res = new LLVOSky(id, pcode, regionp); (not rendered yet)\n      res = NULL; break;",
     "      res = new LLVOSky(id, pcode, regionp); break;")
once(O, "res = new LLVOWLSky(id, pcode, regionp); break;",
     "      // CF-CUT(MISC): res = new LLVOWLSky(id, pcode, regionp); (not rendered yet)\n      res = NULL; break;",
     "      res = new LLVOWLSky(id, pcode, regionp); break;")
O.save()

# -- emboss bump direction (llface.cpp getGeometryVolume)
F = FixFile(LIB + "port/llface.cpp")
once(F, "gSky.mVOSkyp->mBumpSunDir;",
     "                // CF-PORT-NEXT(SKY): gSky.mVOSkyp->mBumpSunDir / getMoon().getDirection() (the environment is not\n"
     "                //                    ported); the emboss offset uses the noon sun until it is.\n"
     "                LLVector3   sun_ray(0.f, 0.f, 1.f);\n"
     "                LLVector3   moon_ray(0.f, 0.f, -1.f);\n",
     "                LLVector3   sun_ray  = gSky.mVOSkyp->mBumpSunDir;\n"
     "                LLVector3   moon_ray = gSky.mVOSkyp->getMoon().getDirection();\n")
if '#include "llsky.h"' not in F.s:
    F.rep('#include "llface.h"\n', '#include "llface.h"\n#include "llsky.h"\n#include "llvosky.h"\n', 1)
F.save()

# -- parcel environment (llviewerparcelmgr.cpp processParcelProperties)
P = FixFile(LIB + "port/llviewerparcelmgr.cpp")
once(P, "LLEnvironment::instance().requestParcel(local_id);",
     "            // CF-PORT-NEXT(ENVIRONMENT): request the parcel's environment when its version changed\n"
     "            // (LLEnvironment::isExtendedEnvironmentEnabled() / requestParcel(local_id))\n"
     "            (void)environment_changed;\n",
     "            if ((LLEnvironment::instance().isExtendedEnvironmentEnabled() && environment_changed))\n"
     "            {\n"
     "                LL_DEBUGS(\"ENVIRONMENT\") << \"Parcel environment version is \" << parcel->getParcelEnvironmentVersion() << LL_ENDL;\n"
     "                LLEnvironment::instance().requestParcel(local_id);\n"
     "            }\n")
P.save()

# -- the sky follows the agent's region (llagent.cpp setRegion(), region crossing)
A = FixFile(LIB + "port/seams/llagent.cpp")
once(A, "gSky.mVOSkyp->setRegion(regionp);",
     "    bool changed = (mRegionp != regionp);\n    mRegionp = regionp;\n",
     "    bool changed = (mRegionp != regionp);\n"
     "    // llagent.cpp setRegion(), verbatim (the region-crossing branch: there was a region)\n"
     "    if (mRegionp && regionp && changed)\n"
     "    {\n"
     "            // Hack to keep sky in the agent's region, otherwise it may get deleted - DJS 08/02/02\n"
     "            // *TODO: possibly refactor into gSky->setAgentRegion(regionp)? -Brad\n"
     "            if (gSky.mVOSkyp)\n"
     "            {\n"
     "                gSky.mVOSkyp->setRegion(regionp);\n"
     "            }\n"
     "    }\n"
     "    mRegionp = regionp;\n")
if '#include "llsky.h"' not in A.s:
    A.rep('#include "llagent.h"\n', '#include "llagent.h"\n#include "llsky.h"\n#include "llvosky.h"\n', 1)
A.save()

# -- RegionInfo (llviewerregion.cpp) and SimulatorViewerTimeMessage (llviewermessage.cpp)
RH = FixFile(LIB + "port/seams/llviewerregion.h")
once(RH, "static void processRegionInfo(", "    static void idleCleanup(F32 max_update_time);\n",
     "    static void idleCleanup(F32 max_update_time);\n"
     "    static void processRegionInfo(LLMessageSystem* msg, void**);   // llviewerregion.cpp, verbatim but the floaters\n")
RH.save()
R = FixFile(LIB + "port/seams/llviewerregion.cpp")
if "void LLViewerRegion::processRegionInfo" not in R.s:
    R.s += (
        "\n// llviewerregion.cpp, verbatim\n"
        "// static\n"
        "void LLViewerRegion::processRegionInfo(LLMessageSystem* msg, void**)\n"
        "{\n"
        "    // send it to 'observers'\n"
        "    // *TODO: switch the floaters to using LLRegionInfoModel\n"
        "    LL_INFOS() << \"Processing region info\" << LL_ENDL;\n"
        "    LLRegionInfoModel::instance().update(msg);\n"
        "    // CF-PORT-NEXT(REGIONINFO): LLFloaterGodTools::processRegionInfo(msg);\n"
        "    // CF-PORT-NEXT(REGIONINFO): LLFloaterRegionInfo::processRegionInfo(msg);\n"
        "}\n")
    R.rep('#include "llviewerregion.h"\n', '#include "llviewerregion.h"\n#include "llregioninfomodel.h"\n', 1)
R.save()
MH = FixFile(LIB + "port/seams/llviewermessage.h")
once(MH, "void process_time_synch(", "void process_object_update(LLMessageSystem *mesgsys, void **user_data);\n",
     "void process_object_update(LLMessageSystem *mesgsys, void **user_data);\n"
     "void process_time_synch(LLMessageSystem *mesgsys, void **user_data);  // llviewermessage.cpp, verbatim\n")
MH.save()
TIME_SYNCH = r'''
// llviewermessage.cpp, verbatim
void process_time_synch(LLMessageSystem *mesgsys, void **user_data)
{
    LLVector3 sun_direction;
    LLVector3 moon_direction;
    LLVector3 sun_ang_velocity;
    F32 phase;
    U64 space_time_usec;

    U32 seconds_per_day;
    U32 seconds_per_year;

    // "SimulatorViewerTimeMessage"
    mesgsys->getU64Fast(_PREHASH_TimeInfo, _PREHASH_UsecSinceStart, space_time_usec);
    mesgsys->getU32Fast(_PREHASH_TimeInfo, _PREHASH_SecPerDay, seconds_per_day);
    mesgsys->getU32Fast(_PREHASH_TimeInfo, _PREHASH_SecPerYear, seconds_per_year);

    // This should eventually be moved to an "UpdateHeavenlyBodies" message
    mesgsys->getF32Fast(_PREHASH_TimeInfo, _PREHASH_SunPhase, phase);
    mesgsys->getVector3Fast(_PREHASH_TimeInfo, _PREHASH_SunDirection, sun_direction);
    mesgsys->getVector3Fast(_PREHASH_TimeInfo, _PREHASH_SunAngVelocity, sun_ang_velocity);

    // CF-CUT(MISC): LLWorld::getInstance()->setSpaceTimeUSec(space_time_usec); (nothing reads the space server time)

    LL_DEBUGS("ENVIRONMENT") << "Sun phase: " << phase << " rad = " << fmodf(phase / F_TWO_PI + 0.25f, 1.f) * 24.f << " h" << LL_ENDL;

    F32 region_phase = LLEnvironment::instance().getRegionProgress();
    if (region_phase >= 0.0f)
    {
        F32 adjusted_phase = fmodf(phase / F_TWO_PI + 0.25f, 1.f);
        F32 delta_phase = adjusted_phase - region_phase;

        LL_DEBUGS("ENVIRONMENT") << "adjusted phase = " << adjusted_phase << " local phase = " << region_phase << " delta = " << delta_phase << LL_ENDL;

        if (!LLEnvironment::instance().isExtendedEnvironmentEnabled() && (fabs(delta_phase) > 0.125))
        {
            LL_INFOS("ENVIRONMENT") << "Adjusting environment to match region. adjustment=" << delta_phase << LL_ENDL;
            LLEnvironment::instance().adjustRegionOffset(delta_phase);
        }
    }

    /* We decode these parts of the message but ignore them
        as the real values are provided elsewhere. */
    (void)sun_direction, (void)moon_direction, (void)phase;
}
'''
M = FixFile(LIB + "port/seams/llviewermessage.cpp")
if "void process_time_synch(" not in M.s:
    M.s += TIME_SYNCH
    M.rep('#include "llviewermessage.h"\n', '#include "llviewermessage.h"\n#include "llenvironment.h"\n', 1)
M.save()

# -- the session
S = FixFile(LIB + "client/cf_session.cpp")
once(S, "_PREHASH_SimulatorViewerTimeMessage",
     "        gMessageSystem->setHandlerFuncFast(_PREHASH_LayerData, handle_layer_data);\n",
     "        gMessageSystem->setHandlerFuncFast(_PREHASH_LayerData, handle_layer_data);\n"
     "        // llstartup.cpp register_viewer_callbacks()\n"
     "        gMessageSystem->setHandlerFuncFast(_PREHASH_RegionInfo,                LLViewerRegion::processRegionInfo);\n"
     "        gMessageSystem->setHandlerFuncFast(_PREHASH_SimulatorViewerTimeMessage,process_time_synch);\n")
once(S, "LLEnvironment::getInstance()->initSingleton();",
     "        // llstartup.cpp STATE_SEED_CAP_GRANTED\n        if ( gViewerWindow != NULL)\n",
     "        // llstartup.cpp STATE_SEED_CAP_GRANTED\n"
     "        // will init images, should be done with caps, but before gSky.init()\n"
     "        LLEnvironment::getInstance()->initSingleton();\n\n"
     "        if ( gViewerWindow != NULL)\n")
once(S, "        gSky.init();\n",
     "        setState(CF_STATE_CONNECTING_REGION);\n        connectCircuit(*region);\n",
     "        // llstartup.cpp STATE_SEED_CAP_GRANTED: \"Initializing sky...\" (after the camera reset, before STATE_WORLD_WAIT)\n"
     "        gSky.init();\n\n"
     "        setState(CF_STATE_CONNECTING_REGION);\n        connectCircuit(*region);\n")
once(S, "            LLEnvironment::instance().loadFromSettings();",
     "            // CF-PORT-NEXT(environment): LLEnvironment::instance().loadFromSettings();",
     "            LLEnvironment::instance().loadFromSettings();")
once(S, "LLEnvironment::instance().update(LLViewerCamera::getInstance());",
     "        display_update_camera();\n        LLViewerCamera::updateFrustumPlanes(*LLViewerCamera::getInstance());\n",
     "        display_update_camera();\n        LLViewerCamera::updateFrustumPlanes(*LLViewerCamera::getInstance());\n\n"
     "        {\n            // llviewerdisplay.cpp display(): \"Env Update\", update all the sky/atmospheric/water settings\n"
     "            LLEnvironment::instance().update(LLViewerCamera::getInstance());\n        }\n")
once(S, "            gSky.updateSky();",
     "        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;\n        gPipeline.stateSort(*LLViewerCamera::getInstance());\n",
     "        LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;\n        gPipeline.stateSort(*LLViewerCamera::getInstance());\n\n"
     "        {\n            // llviewerdisplay.cpp display(): \"update sky\"\n            gSky.updateSky();\n        }\n")
once(S, "gSky.cleanup(); // mVOSkyp",
     "            gAgentWearables.cleanup();\n"
     "            // libcrystalfrost: gAgentCamera.cleanup() and gAgent.cleanup() (seams) are the session's resets below.\n",
     "            gAgentWearables.cleanup();\n"
     "            // libcrystalfrost: gAgentCamera.cleanup() and gAgent.cleanup() (seams) are the session's resets below.\n"
     "            gSky.cleanup(); // mVOSkyp is an inworld object.  (llstartup.cpp reset_login())\n")
once(S, "LLEnvironment::getInstance()->saveToSettings();",
     "    void Session::Impl::saveAccountSettings()\n    {\n        // Store the time of our current logoff\n"
     "        gSavedPerAccountSettings.setU32(\"LastLogoff\", (U32)time_corrected());\n",
     "    void Session::Impl::saveAccountSettings()\n    {\n        // Store the time of our current logoff\n"
     "        gSavedPerAccountSettings.setU32(\"LastLogoff\", (U32)time_corrected());\n\n"
     "        if (LLEnvironment::instanceExists())\n        {\n            //Store environment settings if necessary\n"
     "            LLEnvironment::getInstance()->saveToSettings();\n        }\n")
for inc in ("llenvironment.h", "llsky.h", "llvosky.h"):
    if f'#include "{inc}"' not in S.s:
        S.rep('#include "llviewerthrottle.h"\n', f'#include "llviewerthrottle.h"\n#include "{inc}"\n', 1)
S.save()
print("ok")
