# -*- cmake -*-
# libcrystalfrost: Firestorm's protocol/client code as a single native DLL
# with a flat C API (include/libcrystalfrost.h).
#
# Configure from this directory, not from indra/:
#   cmake -S libcrystalfrost -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config RelWithDebInfo
#
# Upstream Firestorm files are used unmodified wherever possible. Anything
# that has to differ lives under libcrystalfrost/ (see cmake/ for the shims).
cmake_minimum_required(VERSION 3.21)
project(libcrystalfrost C CXX)

if (NOT WIN32)
    message(FATAL_ERROR "libcrystalfrost currently targets Windows x64 only")
endif ()

get_filename_component(CF_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(CF_INDRA_DIR "${CF_ROOT_DIR}/indra")
set(CF_CMAKE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(CF_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (upstream default)" OFF)

# ---------------------------------------------------------------------------
# Settings the upstream build normally receives from the autobuild tool.
# ---------------------------------------------------------------------------
set(ADDRESS_SIZE 64)
set(AUTOBUILD_ADDRSIZE_ENV "64" CACHE STRING "")
set(AUTOBUILD_PLATFORM_ENV "windows64" CACHE STRING "")
set(CF_COMMON_DEFINES "/DLL_WINDOWS=1 /DUNICODE /D_UNICODE /DWINVER=0x0A00 /D_WIN32_WINNT=0x0A00 /D_SECURE_STL=0")
set(LL_BUILD_RELEASE_ENV
    "/O2 /Ob2 /GR /Zi /DLL_RELEASE=1 /DLL_RELEASE_FOR_DOWNLOAD=1 /DNDEBUG /D_HAS_ITERATOR_DEBUGGING=0 ${CF_COMMON_DEFINES}"
    CACHE STRING "")
# libcrystalfrost: the build the renderer ships is RelWithDebInfo (symbols for the stacks the library logs) with
# Firestorm's release defines: LL_RELEASE_FOR_DOWNLOAD compiles out llassert and the other debug-only checks, as in
# the viewer Firestorm ships (with LL_RELEASE_WITH_DEBUG_INFO a failed debug check ended the library's thread).
# Optimized (/O2) with frame pointers kept (/Oy-) so logged stacks stay usable.
set(LL_BUILD_RELWITHDEBINFO_ENV
    "/O2 /Ob2 /Oy- /GR /Zi /DLL_RELEASE=1 /DLL_RELEASE_FOR_DOWNLOAD=1 /DNDEBUG ${CF_COMMON_DEFINES}"
    CACHE STRING "")
set(VIEWER_CHANNEL "libcrystalfrost")
# Upstream relies on the precompiled header for some includes
# (e.g. llwin32headers.h providing winsock), so keep it on.
set(USE_PRECOMPILED_HEADERS ON CACHE BOOL "" FORCE)
set(LL_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_MEDIA_PLUGINS OFF CACHE BOOL "" FORCE)
if (NOT CF_WARNINGS_AS_ERRORS)
    set(VS_DISABLE_FATAL_WARNINGS ON)
endif ()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Upstream module CMakeLists assume the project root is indra/
# (e.g. llcommon uses ${CMAKE_SOURCE_DIR}/llmath).
set(CMAKE_SOURCE_DIR "${CF_INDRA_DIR}")
set(COMMON_CMAKE_DIR "${CF_INDRA_DIR}/cmake")

# Our shims first, then upstream's modules.
set(CMAKE_MODULE_PATH "${CF_CMAKE_DIR}" "${CF_INDRA_DIR}/cmake")

include(Variables)
include(00-Common)
include(Prebuilt)

# Firestorm's OpenSim build (indra/CMakeLists.txt option(OPENSIM)): one library for Second Life and OpenSim grids.
# Every module, upstream included, compiles with it, as Firestorm's do.
option(OPENSIM "OpenSim support" ON)
if (OPENSIM)
  add_compile_definitions(OPENSIM)
  message(STATUS "Compiling with OpenSim support")
endif (OPENSIM)

# Header-only packages that upstream modules expect in the shared
# prebuilt include directory without declaring them.
use_prebuilt_binary(glm)
# Khronos GL headers: llrender headers are included (never linked) by
# llappearance; see port/stubs/cf_llrender_stubs.cpp.
use_prebuilt_binary(glext)
# CA bundle (ca-bundle.crt) the viewer ships for HTTPS.
include(LLCA)
# tinygltf (header-only) for PBR material assets.
include(TinyGLTF)
# FreeType: llui's fonts (llrender's llfontfreetype) lay text out with Firestorm's font files.
include(FreeType)

# ---------------------------------------------------------------------------
# Upstream modules (unmodified).
# ---------------------------------------------------------------------------
set(CF_UPSTREAM_MODULES
    llcommon
    llmath
    llmeshoptimizer
    llfilesystem
    llxml
    llcorehttp
    llmessage
    llimagej2coj
    llimage
    llcharacter            # joints, visual params, motions (no GL)
    llinventory            # permissions / sale info / wearable types
    llphysicsextensionsos  # LLConvexDecomposition (llmodel.cpp)
)
# llwebrtc: Google's libwebrtc behind a small C++ interface, its own DLL (static CRT, C++20) as in the viewer.
# Voice chat on the SL grid (port/llvoicewebrtc.cpp). Upstream module, unmodified.
add_subdirectory("${CF_INDRA_DIR}/llwebrtc" "${CMAKE_BINARY_DIR}/indra/llwebrtc")
add_subdirectory("${CF_INDRA_DIR}/llprecompiled" "${CMAKE_BINARY_DIR}/indra/llprecompiled")
foreach (_module ${CF_UPSTREAM_MODULES})
    add_subdirectory("${CF_INDRA_DIR}/${_module}" "${CMAKE_BINARY_DIR}/indra/${_module}")
endforeach ()

# Each upstream module calls project(), which resets CMAKE_SOURCE_DIR to our
# directory, so its "${CMAKE_SOURCE_DIR}/llmath" include paths miss. Add the
# real paths here instead of editing upstream files.
target_include_directories(llprecompiled PRIVATE "${CF_INDRA_DIR}/llmath")
target_include_directories(llcommon PRIVATE "${CF_INDRA_DIR}/llmath")

# llcorehttp's _httpoprequest.cpp is compiled from the library's copy (port/upstream/llcorehttp): the default
# User-Agent is the viewer's, not Firestorm's APP_NAME (LL's Third-Party Viewer Policy 2.c.ii). The upstream file
# stays unmodified.
get_target_property(CF_LLCOREHTTP_SOURCES llcorehttp SOURCES)
list(REMOVE_ITEM CF_LLCOREHTTP_SOURCES _httpoprequest.cpp)
list(APPEND CF_LLCOREHTTP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/port/upstream/llcorehttp/_httpoprequest.cpp")
set_property(TARGET llcorehttp PROPERTY SOURCES ${CF_LLCOREHTTP_SOURCES})
target_include_directories(llcorehttp PRIVATE "${CF_INDRA_DIR}/llcorehttp")

# ---------------------------------------------------------------------------
# llappearance, unmodified. Its CMakeLists links llrender (OpenGL), so the
# sources are built here instead: llrender headers on the include path, and
# the llrender symbols they reference defined in a stub file: no-ops for the
# GL calls (they only run for local texture compositing, never used with
# server bakes), plus the texture base classes the ported LLViewerTexture
# derives from (LLTexture, LLGLTexture: state only, no GL texture).
# ---------------------------------------------------------------------------
set(CF_LLAPPEARANCE_SOURCES
    llavatarappearance.cpp
    llavatarjoint.cpp
    llavatarjointmesh.cpp
    lldriverparam.cpp
    lllocaltextureobject.cpp
    llpolyskeletaldistortion.cpp
    llpolymesh.cpp
    llpolymorph.cpp
    lltexglobalcolor.cpp
    lltexlayer.cpp
    lltexlayerparams.cpp
    llwearable.cpp
    llwearabledata.cpp
    llwearabletype.cpp
    llviewervisualparam.cpp
    llavatarappearancedefines.cpp
)
list(TRANSFORM CF_LLAPPEARANCE_SOURCES PREPEND "${CF_INDRA_DIR}/llappearance/")
add_library(cf_llappearance STATIC ${CF_LLAPPEARANCE_SOURCES} port/stubs/cf_llrender_stubs.cpp)
target_include_directories(cf_llappearance
    PUBLIC  "${CF_INDRA_DIR}/llappearance"
            "${CF_INDRA_DIR}/llrender"
            "${CF_INDRA_DIR}/llwindow"
            "${CF_INDRA_DIR}/llui"
            "${CF_INDRA_DIR}/llprimitive"
    # LLGLTexture::getMask() reads the pick masks (port/cf_pick_mask.h)
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/port")
target_link_libraries(cf_llappearance PUBLIC
    llcharacter llinventory llimage llfilesystem llmath llxml llmessage llcorehttp llcommon)
target_precompile_headers(cf_llappearance REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
# llaudio, unmodified: Firestorm's audio engine (sources, data, channel priorities, the Ogg Vorbis decode manager).
# Its CMakeLists picks an OpenAL or FMOD back end and the window library; here the back end is the library's own
# (client/cf_audio.cpp: the voices go to the renderer), so the engine's sources are built without one.
# ---------------------------------------------------------------------------
include(Audio)      # ll::vorbis (ogg_vorbis prebuilt)
add_library(cf_llaudio STATIC
    "${CF_INDRA_DIR}/llaudio/llaudioengine.cpp"
    "${CF_INDRA_DIR}/llaudio/lllistener.cpp"
    "${CF_INDRA_DIR}/llaudio/llaudiodecodemgr.cpp"
    "${CF_INDRA_DIR}/llaudio/llvorbisencode.cpp")
target_include_directories(cf_llaudio PUBLIC "${CF_INDRA_DIR}/llaudio")
target_link_libraries(cf_llaudio PUBLIC llcommon llmath llmessage llfilesystem ll::vorbis)
target_precompile_headers(cf_llaudio REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
# llui, unmodified: Firestorm's widget library. It holds the real widget tree
# (built from the XUI files by LLUICtrlFactory), the floaters, settings bound
# to controls, the text and line editors; Unity draws it and sends input back
# (the UI bridge). Its CMakeLists links llrender and llwindow, so the sources
# are built here: their headers on the include path, and the symbols llui
# references defined in port/stubs/cf_llui_stubs.cpp (drawing as no-ops,
# fonts measured without GL, a headless window and keyboard). An OBJECT
# library so every widget's static registration links in.
# Spell checking (the notecards'): with CF_HUNSPELL on, llspellcheck.cpp is built
# with Firestorm's hunspell prebuilt and the dictionaries package is copied
# beside the DLLs (app_settings/dictionaries). Off, LLSpellChecker is a
# disabled stand-in in the stub file. CF-PORT-NEXT(SPELLCHECK): CF_HUNSPELL
# downloads the libhunspell and dictionaries 3p packages (autobuild.xml).
# ---------------------------------------------------------------------------
option(CF_HUNSPELL "Spell checking: build llui's llspellcheck.cpp with Firestorm's hunspell and dictionaries prebuilts" OFF)
set(CF_LLUI_SOURCES
    fsregistrarutils.cpp llaccordionctrl.cpp llaccordionctrltab.cpp llbadge.cpp llbadgeholder.cpp
    llbadgeowner.cpp llbutton.cpp llchatentry.cpp llchatmentionhelper.cpp llcheckboxctrl.cpp
    llclipboard.cpp llcombobox.cpp llcommandmanager.cpp llconsole.cpp llcontainerview.cpp
    llctrlselectioninterface.cpp lldockablefloater.cpp lldockcontrol.cpp lldraghandle.cpp
    lleditmenuhandler.cpp llemojidictionary.cpp llemojihelper.cpp llf32uictrl.cpp llfiltereditor.cpp
    llflashtimer.cpp llflatlistview.cpp llfloater.cpp llfloaterreg.cpp llfloaterreglistener.cpp
    llflyoutbutton.cpp llfocusmgr.cpp llgestureautocompletehelper.cpp llfolderview.cpp
    llfolderviewitem.cpp llfolderviewmodel.cpp lliconctrl.cpp llkeywords.cpp lllayoutstack.cpp
    lllineeditor.cpp llloadingindicator.cpp lllocalcliprect.cpp llmenubutton.cpp llmenugl.cpp
    llmodaldialog.cpp llmultifloater.cpp llmultislider.cpp llmultisliderctrl.cpp llnotifications.cpp
    llnotificationslistener.cpp llnotificationsutil.cpp llpanel.cpp llprogressbar.cpp llradiogroup.cpp
    llresizebar.cpp llresizehandle.cpp llresmgr.cpp llrngwriter.cpp llscrollbar.cpp
    llscrollcontainer.cpp llscrollingpanellist.cpp llscrolllistcell.cpp llscrolllistcolumn.cpp
    llscrolllistctrl.cpp llscrolllistitem.cpp llsearcheditor.cpp llslider.cpp llsliderctrl.cpp
    llspinctrl.cpp llstatbar.cpp llstatgraph.cpp llstatview.cpp llstyle.cpp lltabcontainer.cpp
    lltextbase.cpp lltextbox.cpp lltexteditor.cpp lltextparser.cpp lltextutil.cpp lltextvalidate.cpp
    lltimectrl.cpp lltrans.cpp lltransutil.cpp lltoggleablemenu.cpp lltoolbar.cpp lltooltip.cpp
    llui.cpp lluicolor.cpp lluicolortable.cpp lluictrl.cpp lluictrlfactory.cpp lluistring.cpp
    lluiusage.cpp llundo.cpp llurlaction.cpp llurlentry.cpp llurlmatch.cpp llurlregistry.cpp
    llviewborder.cpp llviewinject.cpp llviewmodel.cpp llview.cpp llviewquery.cpp
    llviewereventrecorder.cpp llvirtualtrackball.cpp llwindowshade.cpp llxuiparser.cpp llxyvector.cpp
)
if (CF_HUNSPELL)
    list(APPEND CF_LLUI_SOURCES llspellcheck.cpp)
endif ()
list(TRANSFORM CF_LLUI_SOURCES PREPEND "${CF_INDRA_DIR}/llui/")
# The parts of llwindow and llrender llui needs that have no OS window or GL,
# unmodified: the keyboard and mouse-handler bases, cursor names, Firestorm's
# own headless window and keyboard, and LLUIImage.
list(APPEND CF_LLUI_SOURCES
    "${CF_INDRA_DIR}/llwindow/llkeyboard.cpp"
    "${CF_INDRA_DIR}/llwindow/llkeyboardheadless.cpp"
    "${CF_INDRA_DIR}/llwindow/llwindowheadless.cpp"
    "${CF_INDRA_DIR}/llwindow/llmousehandler.cpp"
    "${CF_INDRA_DIR}/llwindow/llcursortypes.cpp"
    "${CF_INDRA_DIR}/llwindow/llwindowcallbacks.cpp"
    "${CF_INDRA_DIR}/llrender/lluiimage.cpp"
    # llrender's 2D drawing and fonts, unmodified; their GL entry points record the UI draw list
    # (client/cf_ui_draw.cpp), llfontgl.cpp is ported (port/llfontgl.cpp: glyphs into the draw list)
    "${CF_INDRA_DIR}/llrender/llrender2dutils.cpp"
    "${CF_INDRA_DIR}/llrender/llfontfreetype.cpp"
    "${CF_INDRA_DIR}/llrender/llfontregistry.cpp"
    "${CF_INDRA_DIR}/llrender/llfontvertexbuffer.cpp"
    port/llfontgl.cpp
    port/stubs/cf_llfont_stubs.cpp
    client/cf_ui_draw.cpp)
add_library(cf_llui OBJECT ${CF_LLUI_SOURCES} port/stubs/cf_llui_stubs.cpp)
target_include_directories(cf_llui
    PUBLIC  "${CF_INDRA_DIR}/llui"
            "${CF_INDRA_DIR}/llrender"
            "${CF_INDRA_DIR}/llwindow"
            "${CF_INDRA_DIR}/llinventory")
target_include_directories(cf_llui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/client")   # cf_ui_draw.h
target_link_libraries(cf_llui PUBLIC
    llinventory llimage llfilesystem llmath llxml llmessage llcorehttp llcommon ll::freetype)
target_precompile_headers(cf_llui REUSE_FROM llprecompiled)
if (CF_HUNSPELL)
    include(Hunspell)       # ll::hunspell (libhunspell) and the dictionaries package
    target_link_libraries(cf_llui PUBLIC ll::hunspell)
    target_compile_definitions(cf_llui PRIVATE CF_HUNSPELL=1)
endif ()

# ---------------------------------------------------------------------------
# cf_port: Firestorm's newview object layer, copied into port/ with bodies
# verbatim and cuts marked CF-CUT(<category>). port/seams/ holds headers
# named like the Firestorm headers the ported code includes, standing in for
# the classes libcrystalfrost does not port (see the comment atop each seam).
# indra/newview is deliberately NOT on the include path.
#
# Step 1 (object layer), step 2 (volumes, meshes, skinning), step 3 (object
# cache: LLVOCache, the region cache side, VO-cache culling) and step 4
# (avatars and attachments: LLVOAvatar, LLVOAvatarSelf, LLControlAvatar, the
# viewer joints and attachment points, LLViewerTexLayerSet, LLAgentWearables,
# LLAttachmentsMgr). Step 5 links it into libcrystalfrost_core: the session runs
# these classes (client/cf_session.cpp), client/cf_port_services.cpp provides
# what the seams declare (LLMaterialMgr, the GLTF material list, the texture
# source, LLVolumeImplFlexible::updateClass), and client/cf_render_emit.cpp is
# the render bridge that turns drawables into renderer events.
# Inventory step A (inventory core): LLInventoryModel (gInventory, the disk
# cache, the inventory message handlers), LLViewerInventoryItem/Category and
# the inventory callbacks, AISAPI/AISUpdate, LLInventoryModelBackgroundFetch,
# the inventory observers, the non-UI part of llinventoryfunctions,
# LLViewerFolderType, LLViewerAssetType, gGenericDispatcher and
# LLHTTPRetryPolicy. Nothing registers or drives them yet (session step).
# Inventory step B (wearables): the real LLAgentWearables (replacing the
# step-4 stand-in), LLViewerWearable, LLWearableList (wearable assets through
# gAssetStorage), LLInitialWearablesFetch (legacy AgentWearablesUpdate) and
# LLOutfitObserver. LLAppearanceMgr stays a seam (step C); nothing drives
# them yet (session step).
# Inventory step C (appearance manager): the real LLAppearanceMgr (replacing
# the step A/B stand-in): the COF, LLWearableHoldingPattern (COF -> wearable
# assets -> LLAgentWearables::setWearableOutfit), attachments and gestures from
# the COF, server appearance (bake) requests, the outfit wear / take off /
# save functions, and the callAfter*Fetch helpers; plus the non-UI free
# functions of llinventorybridge (rez_attachment). Nothing drives it yet
# (session step).
# ---------------------------------------------------------------------------
set(CF_PORT_SOURCES
    port/llviewerobject.cpp
    port/llviewerpartsource.cpp      # particle sources (the particles are the renderer's, CF-CUT(PARTICLES-GPU))
    port/llviewerpartsim.cpp
    port/llhudobject.cpp             # HUD effects: beams, points, spirals (their particles); text/icons cut
    port/llhudeffect.cpp
    port/llhudeffecttrail.cpp
    port/llhudmanager.cpp
    port/lggbeammaps.cpp             # Firestorm selection beam shapes and colours (FSBeamShape, FSBeamColorFile)
    port/lggbeamscolors.cpp
    port/cf_llvertexbuffer.cpp       # llrender's LLVertexBuffer in CPU memory (batched geometry)
    port/llface.cpp
    port/llspatialpartition.cpp
    port/llviewerobjectlist.cpp
    port/llvieweroctree.cpp
    port/llvovolume.cpp
    port/llmeshrepository.cpp
    port/llskinningutil.cpp
    port/llsculptidsize.cpp
    port/llviewertextureanim.cpp
    port/llvocache.cpp
    port/llvoavatar.cpp
    port/llvoavatarself.cpp
    port/llcontrolavatar.cpp
    port/llemote.cpp
    port/llfetchedgltfmaterial.cpp
    port/llgltfmateriallist.cpp
    port/llmaterialmgr.cpp
    port/llphysicsmotion.cpp
    port/llviewerjoint.cpp
    port/llviewerjointmesh.cpp
    port/llviewerjointattachment.cpp
    port/llviewertexlayer.cpp
    port/llagentwearables.cpp
    # CF-CUT(OUTFIT-CS): port/llagentwearablesfetch.cpp (LLInitialWearablesFetch / LLLibraryOutfitsFetch run in C#, API 72)
    port/llviewerwearable.cpp
    port/llwearablelist.cpp
    port/lloutfitobserver.cpp
    port/llappearancemgr.cpp
    port/llinventorybridge.cpp
    port/llattachmentsmgr.cpp
    port/llviewerassetstorage.cpp
    port/llinventorymodel.cpp
    port/llviewerinventory.cpp
    port/llaisapi.cpp
    port/llinventorymodelbackgroundfetch.cpp
    port/llinventoryobserver.cpp
    port/llinventoryfunctions.cpp
    port/llviewerfoldertype.cpp
    port/llviewerassettype.cpp
    port/llviewergenericmessage.cpp
    port/llhttpretrypolicy.cpp
    port/llviewertexturelist.cpp     # LLUIImageList (the rest of the file is the seam)
    port/cf_ui_pixels.cpp            # pixels of the textures the UI draws (local GL textures, map tiles)
    # Nearby chat (on llui): incoming chat to the console and the nearby chat floater, the chat bars, sending.
    # OPENSIM (newview/CMakeLists.txt): fsslurl.cpp and fsgridhandler.cpp replace llslurl.cpp and llviewernetwork.cpp.
    port/fsslurl.cpp
    port/fsgridhandler.cpp
    port/lfsimfeaturehandler.cpp
    port/fsworldmapmessage.cpp        # OPENSIM: llworldmapmessage.cpp uses it for OpenSim grids
    # Login (Firestorm's own path): the secure store (bin_conf.dat: credentials, the MFA hash), the machine id
    # behind it and the login's mac/id0.
    port/llsecapi.cpp
    port/llsechandler_basic.cpp
    port/llmachineid.cpp
    port/llhasheduniqueid.cpp
    # LLLoginInstance -> LLLogin (viewer_components/login) -> the "LLXMLRPCTransaction" pump -> LLXMLRPCListener.
    port/lllogininstance.cpp
    port/lllogin.cpp
    port/llxmlrpclistener.cpp
    port/llxmlrpctransaction.cpp
    # FSPanelLogin's logic without widgets (the renderer draws the login screen) and llstartup.cpp's login states.
    port/fspanellogin.cpp
    port/cf_startup_login.cpp
    port/fskeywords.cpp
    port/lggcontactsets.cpp
    port/fscommon.cpp
    port/fsexportperms.cpp
    port/cf_avatar_export.cpp
    port/cf_viewer_stats.cpp
    port/llfloaterabout.cpp
    port/cf_about_model.cpp
    port/cf_avatar_import.cpp
    port/llviewerchat.cpp
    port/fsconsoleutils.cpp
    port/llnotificationmanager.cpp
    port/llfloaterimnearbychathandler.cpp
    # Notifications (script dialogs, llTextBox, llLoadURL, permission questions, offers, toasts, alerts): Firestorm's
    # handlers decide; the renderer builds the windows (port/cf_notify_bridge.h)
    port/llcommunicationchannel.cpp
    port/llnotificationhandlerutil.cpp
    port/llnotificationscripthandler.cpp
    port/llnotificationofferhandler.cpp
    port/llnotificationalerthandler.cpp
    port/llscriptfloater.cpp
    port/seams/llscreenchannel.cpp
    port/cf_notify_bridge.cpp
    port/cf_script_messages.cpp
    # CF-CUT(UI): port/fschathistory.cpp, port/fschatoptionsmenu.cpp (the llui chat history widget and the chat
    # options menu: the chat windows are the renderer's, port/cf_chat_model.h)
    port/llautoreplace.cpp
    port/lloutputmonitorctrl.cpp
    port/fsnearbychatcontrol.cpp
    port/fsnearbychatvoicemonitor.cpp
    port/fsnearbychathub.cpp
    port/fsfloaternearbychat.cpp
    # The chat windows are the renderer's: the UI model channel and the chat model (seams publish to it)
    port/cf_ui_model.cpp
    port/cf_chat_model.cpp
    port/seams/llfloateremojipicker.cpp
    port/lllogchat.cpp
    port/llfloatersearchreplace.cpp
    # Notecards and scripts (port/cf_preview_model.h): the preview floaters, the script editor, the syntax
    # definitions, the notecards' text editor with embedded items
    port/llpreview.cpp
    port/llpreviewnotecard.cpp
    port/llpreviewscript.cpp
    port/llscripteditor.cpp
    port/llsyntaxid.cpp
    port/llviewertexteditor.cpp
    port/fslslpreprocviewer.cpp
    port/fsscriptlibrary.cpp
    port/fslslpreproc.cpp               # the LSL preprocessor (boost::wave)
    port/llexternaleditor.cpp           # the external editor (ExternalEditor, LL_SCRIPT_EDITOR)
    port/llscripteditorws.cpp           # the WebSocket server outside editors connect to (llcorehttp's LLWebsocketMgr)
    port/llpublishedobjectmgr.cpp
    port/llfloatergotoline.cpp
    port/llfloaterscriptedprefs.cpp     # "script_colors"
    port/llfloaterscriptdebug.cpp       # "script_debug", "script_debug_output"
    port/llfloaterscriptrecover.cpp     # "script_recover"
    port/llviewerhelp.cpp               # LLUI's help (mHelpImpl): help topics open in the renderer's web window
    port/llviewerhelputil.cpp
    port/cf_preview_model.cpp           # the notecard and script windows' renderer channel "preview"
    port/llfloatersettingsdebug.cpp  # Debug Settings (Ctrl+Alt+Shift+S)
    # Mini map (Ctrl+Shift+M): the floater, the map view, the parcel ownership grid, the region's map tile
    port/llfloatermap.cpp
    port/llnetmap.cpp
    port/llviewerparceloverlay.cpp
    port/seams/llsurface.cpp
    # World map (Ctrl+M): the renderer's window and beacon; the map's data, messages, tiles, view logic and the
    # tracker are Firestorm's (port/cf_world_map_model.h). LLWorldMapView's statics are the mini map's too.
    port/llworldmipmap.cpp
    port/llworldmap.cpp
    port/llworldmapmessage.cpp
    port/llworldmapview.cpp
    port/llfloaterworldmap.cpp
    port/lltracker.cpp
    port/lllandmarklist.cpp
    port/cf_world_map_model.cpp
    port/llfloatersidepanelcontainer.cpp
    port/llsidetraypanelcontainer.cpp
    # Inventory (Ctrl+I): the floater's side panel, the main panel and its tabs, the inventory folder view (its
    # model, filter and item bridges), the inbox, custom tabs
    port/llsidepanelinventory.cpp
    port/llpanelmaininventory.cpp
    port/llinventorypanel.cpp
    port/llfolderviewmodelinventory.cpp
    port/llinventoryfilter.cpp
    port/llinventoryicon.cpp
    port/lldndbutton.cpp
    port/fsinventorycustomtabs.cpp
    port/llpanelmarketplaceinbox.cpp
    port/llpanelmarketplaceinboxinventory.cpp
    port/seams/cf_inventory_floaters.cpp
    port/sanitycheck.cpp
    port/llcolorswatch.cpp
    port/llviewerassetupload.cpp
    port/llfloatercolorpicker.cpp       # the colour picker (port/cf_colorpicker_model.h)
    port/cf_colorpicker_model.cpp
    port/cf_texturepicker_model.cpp     # the texture picker (port/cf_texturepicker_model.h)
    port/cf_folder_rows.cpp             # folder views published as rows (port/cf_folder_rows.h)
    port/cf_inventory_model.cpp         # the inventory floaters (port/cf_inventory_model.h)
    port/cf_upload_model.cpp            # the upload floaters (port/cf_upload_model.h)
    port/cf_popup_mirror.cpp            # llui popup menus drawn by the renderer (port/cf_popup_mirror.h)
    port/cf_file_picker.cpp             # the OS file picker, opened by the renderer (port/cf_file_picker.h)
    port/llfloaternamedesc.cpp          # upload floaters: name / description, sound, script
    port/llfloaterimagepreview.cpp      # the image upload floater
    port/llfloaterbvhpreview.cpp        # the animation upload floaters
    port/lluiavatar.cpp                 # the upload previews' avatar
    port/lluploaddialog.cpp             # the modal upload box
    port/llviewermenufile.cpp           # the File menu's uploads
    port/cf_dnd_give.cpp                # drops that give: IM conversations, profiles (port/cf_dnd_give.cpp)
    port/cf_dnd_model.cpp               # drag and drop driven by the renderer (port/cf_dnd_model.h)
    port/llpanelemojicomplete.cpp
    port/llstylemap.cpp
    port/NACLantispam.cpp
    port/lltoolbarview.cpp
    port/cf_toolbar_model.cpp           # the toolbars, the bottom tray and the toybox as the renderer's (port/cf_toolbar_model.h)
    port/cf_streamtitle_model.cpp       # the stream title floater as the renderer's (port/cf_streamtitle_model.h)
    port/cf_menubar_model.cpp           # the top menu bar as the renderer's (port/cf_menubar_model.h)
    port/cf_context_menu_model.cpp      # the right-click menus as the renderer's (port/cf_context_menu_model.h)
    port/cf_progress_model.cpp          # the progress screen as the renderer's (port/cf_progress_model.h)
    port/cf_view_mirror.cpp             # real llui panels published by XUI name (port/cf_view_mirror.h)
    port/cf_statusbar_model.cpp         # the status bar as the renderer's (port/cf_statusbar_model.h)
    port/cf_navbar_model.cpp            # the navigation bar as the renderer's (port/cf_navbar_model.h)
    # The navigation bar (Firestorm's, verbatim with marked cuts): the bar, its widgets, the teleport and typed
    # location histories, the landmark lookups
    port/llnavigationbar.cpp
    port/lllocationinputctrl.cpp
    port/llurllineeditorctrl.cpp
    port/llsearchcombobox.cpp
    port/llfavoritesbar.cpp
    port/llteleporthistory.cpp
    port/llteleporthistorystorage.cpp
    port/lllocationhistory.cpp
    port/lllandmarkactions.cpp
    port/cf_pulldown_model.cpp          # the status bar's pulldowns as the renderer's (port/cf_pulldown_model.h)
    port/llpanelpulldown.cpp
    port/llpanelvolumepulldown.cpp
    port/llpanelpresetscamerapulldown.cpp
    port/llpanelpresetspulldown.cpp
    port/llpanelnearbymedia.cpp
    port/llpresetsmanager.cpp
    port/llfloatercamera.cpp            # LLFloaterCamera::switchToPreset only (port/seams/llfloatercamera.h)
    port/lltransientfloatermgr.cpp
    port/lltransientdockablefloater.cpp
    port/fsfloaterimcontainer.cpp
    port/llcallingcard.cpp
    port/fsfloatercontacts.cpp
    port/fscontactsfriendsmenu.cpp
    port/fsfavoritegroups.cpp
    port/fsscrolllistctrl.cpp
    port/llgrouplist.cpp
    port/llgroupiconctrl.cpp
    port/lllistcontextmenu.cpp
    port/llpopupview.cpp
    port/llgroupmgr.cpp
    port/fsregioncross.cpp
    port/cf_object_messages.cpp
    port/cf_chat_messages.cpp
    port/cf_teleport_messages.cpp       # teleports and region crossings (port/cf_teleport.h)
    port/llcommandhandler.cpp           # secondlife:///app/<cmd> handlers register here (verbatim)
    port/llurldispatcher.cpp            # SLURL dispatch: app commands, location SLURLs, the teleport SLapp
    port/cf_render_bridge.cpp
    port/lleventpoll.cpp
    port/seams/llagent.cpp
    port/llagentcamera.cpp
    port/llfollowcam.cpp
    port/seams/llappcorehttp.cpp
    port/seams/llappviewer.cpp
    port/seams/lldrawable.cpp
    port/seams/llviewercamera.cpp
    port/seams/llviewerdisplay.cpp
    port/seams/llviewerregion.cpp
    port/seams/llviewertexture.cpp
    port/seams/llworld.cpp
    port/lltooldraganddrop.cpp         # the drag-and-drop tool (port/cf_dnd_model.h drives it)
    port/seams/pipeline.cpp
    # RLVa (RestrainedLove), verbatim with marked cuts; on when the RestrainedLove setting is on
    port/rlvhandler.cpp
    port/rlvhelper.cpp
    port/rlvcommon.cpp
    port/rlvactions.cpp
    port/rlvlocks.cpp
    port/rlvinventory.cpp
    port/rlvextensions.cpp
    port/rlveffects.cpp
    port/rlvui.cpp
    port/rlvfloaters.cpp
    port/llvisualeffect.cpp
    # Voice: LLVoiceClient, LLWebRTCVoiceClient and (OPENSIM) LLVivoxVoiceClient, verbatim with marked cuts. The
    # region's VoiceServerType picks the module: webrtc -> llvoicewebrtc; vivox/none -> llvoicevivox driving SLVoice.exe
    # (Vivox or FreeSWITCH grids).
    port/llvoiceclient.cpp
    port/llvoicevivox.cpp
    port/llvoicecallhandler.cpp        # secondlife:///app/voicecallavatar (Firestorm's file, verbatim)
    port/fsslurlcommand.cpp            # secondlife:///app/firestorm, /fshelp
    port/llfloatersearch.cpp           # secondlife:///app/search (the handler only)
    port/llchatitemscontainerctrl.cpp  # secondlife:///app/object (the handler only)
    port/llviewerfloaterreg.cpp        # secondlife:///app/openfloater (the handler only)
    port/llvoicewebrtc.cpp
    port/llnearbyvoicemoderation.cpp
    port/llpanelvoicedevicesettings.cpp   # Preferences > Sound > voice devices (panel_sound_devices.xml)
    port/seams/llviewerwindow.cpp
    port/llmutelist.cpp
    port/llselectmgr.cpp
    port/llviewerparcelmgr.cpp
    port/seams/llviewermessage.cpp
    port/lltool.cpp
    port/llviewerinput.cpp
    port/lltoolfocus.cpp
    port/lltoolgun.cpp
    port/lltoolcomp.cpp
    port/lltoolgrab.cpp
    port/lltoolmgr.cpp
    port/lltoolpie.cpp
    port/llviewermediafocus.cpp
    port/cf_viewer_media_mirror.cpp   # CF-PORT(MEDIA): LLViewerMedia/LLViewerMediaImpl mirrors of the C# impl list
    port/cf_web_floaters.cpp          # libcrystalfrost: web page floaters (destinations)
    port/llmoveview.cpp
    port/llfloaterpreference.cpp
    port/cf_prefs_model.cpp             # the preferences as the renderer's (port/cf_prefs_model.h)
    port/llviewercontrol.cpp
    port/llviewerthrottle.cpp
    port/llenvironment.cpp
    port/llsettingsvo.cpp
    port/llsky.cpp
    port/llreflectionmap.cpp
    port/llreflectionmapmanager.cpp
    port/llvosky.cpp
    port/lllegacyatmospherics.cpp
    port/llvowlsky.cpp
    port/llwlhandlers.cpp
    port/llregioninfomodel.cpp
    port/llestateinfomodel.cpp
    port/lldrawpoolwlsky.cpp
    port/seams/lldrawpool.cpp
    port/llagentaccess.cpp
    port/fsdroptarget.cpp
    port/fspanelpreferenceuisounds.cpp
    port/llavatarpropertiesprocessor.cpp
    port/cf_profile_model.cpp           # the profile windows' model (LLFloaterProfile, LLPanelProfile*, port/cf_profile_model.h)
    port/llfloaterpay.cpp               # the pay windows' model (LLFloaterPay)
    port/cf_group_widgets.cpp           # the group windows' widget models (port/cf_group_widgets.h)
    port/cf_group_model.cpp             # the group profile / creation windows' model (FSFloaterGroup, LLPanelGroup*, port/cf_group_model.h)
    port/cf_group_roles.cpp             # the group profile's Members & Roles tab (llpanelgrouproles.cpp)
    port/cf_group_windows.cpp           # the group invite, ban, titles and picker windows' models
    port/cf_model_window.cpp            # the search window's / avatar picker's window model (port/cf_model_window.h)
    port/fsfloatersearch.cpp            # the search window's model (FSFloaterSearch and its panels, port/cf_search_model.h)
    port/llfloateravatarpicker.cpp      # the avatar picker's model (LLFloaterAvatarPicker)
    port/lleventnotifier.cpp            # event reminders and EventInfoReply (LLEventNotifier)
    port/llsearchhistory.cpp            # the search editors' history (LLSearchHistory)
    port/fsgrouptitleregionmgr.cpp      # region-based group titles (FSGroupTitleRegionMgr)
    port/llproductinforequest.cpp       # the land SKU descriptions (the group land list)
    port/llagentbenefits.cpp            # the account benefits (group limits and costs, upload costs, picks, attachments)
    port/llgiveinventory.cpp
    port/llvoinventorylistener.cpp
    port/cf_money_messages.cpp          # give_money, process_money_balance_reply (llviewermessage.cpp)
    port/llremoteparcelrequest.cpp
    port/llclassifiedinfo.cpp
    port/llagentpicksinfo.cpp
    port/lldateutil.cpp
    port/llkeyconflict.cpp
    port/llsetkeybinddialog.cpp
    port/lljoystickbutton.cpp
    port/lltoolselect.cpp
    port/seams/cf_face_pick.cpp
    port/cf_pick_mask.cpp
    port/cf_world_pick.cpp
    port/cf_hover_text.cpp         # llSetText hover text: the RLVa filters and anchor (LLHUDText, split)
    port/cf_object_description.cpp # an object's description for the renderer (CF_EVENT_OBJECT_DESCRIPTION)
    port/cf_object_tools.cpp       # generic object tools for renderer windows (channel "object_tools")
    port/llparcelselection.cpp
    port/llagentui.cpp
    port/llviewermenu.cpp
    port/piemenu.cpp
    port/pieslice.cpp
    port/pieseparator.cpp
    port/pieautohide.cpp
    port/llsearchableui.cpp
    port/llstatusbar.cpp
    port/seams/cf_menu_unported.cpp
    port/seams/cf_prefs_unwired.cpp
    # the build floater (LLFloaterTools) and build mode (port/cf_build_model.h)
    port/cf_build_model.cpp             # the build floater's renderer channel "build"
    port/llfloatertools.cpp
    port/llpanelpermissions.cpp
    port/llpanelobject.cpp
    port/llpanelvolume.cpp
    port/fspanelface.cpp
    port/llpanelcontents.cpp
    port/llpanelland.cpp
    port/llfloaterbuildoptions.cpp
    port/lltexturectrl.cpp
    port/lltoolselectrect.cpp
    port/lltoolplacer.cpp
    port/lltoolface.cpp
    port/lltoolindividual.cpp
    port/lltoolpipette.cpp
    port/lltoolselectland.cpp
    port/qtoolalign.cpp
    port/seams/llmanip.cpp
    port/cf_manip_model.cpp             # the manipulators' renderer channel "manip" (port/cf_manip_model.h)
    port/cf_tool_model.cpp              # the renderer's LLToolMgr, mirrored: channel "tools" (port/cf_tool_model.h)
    port/cf_select_rect.cpp             # the rectangle selection as the renderer's (port/cf_select_rect.h)
    port/cf_manip_rotate.cpp            # LLManipRotate's selection side
    port/cf_manip_scale.cpp             # LLManipScale's selection side
    port/cf_sent_transforms.cpp         # echoes of the transforms the viewer sent (no rubber-banding while editing)
    port/llpanelobjectinventory.cpp
    port/seams/llfloaterobjectweights.cpp
    port/llaudiosourcevo.cpp           # LLAudioSourceVO: an object's sound source (verbatim)
    port/lldeferredsounds.cpp          # UI sounds held while the progress screen is up (verbatim)
    port/cf_sound_messages.cpp         # SoundTrigger, PreloadSound, AttachedSound, AttachedSoundGainChange
    port/seams/lltoolbrush.cpp
    port/seams/llvotree.cpp
    port/seams/llmaterialeditor.cpp     # LLMaterialEditor's permission checks (the texture panel's PBR controls)
    port/seams/llweb.cpp
    port/llimview.cpp
    port/llimprocessing.cpp
    port/exogroupmutelist.cpp
    port/llavatariconctrl.cpp
    port/llvoicechannel.cpp
    port/llspeakers.cpp
    port/cf_im_messages.cpp
    port/llconversationlog.cpp
    port/seams/fsdata.cpp
    port/fsfloaterim.cpp
    # CF-CUT(UI): port/fspanelimcontrolpanel.cpp (the IM floater's control panel: the session's "participants" go to
    # the renderer)
    port/fsparticipantlist.cpp          # the voice controls floater's participant list (FSFloaterVoiceControls)
    port/fsfloatervoicecontrols.cpp     # the voice floaters (port/cf_voice_model.h)
    port/llfloatervoicevolume.cpp
    port/llinspect.cpp
    port/llspeakingindicatormanager.cpp
    port/cf_voice_model.cpp
    port/llavatarlist.cpp
    port/llavatarlistitem.cpp
    port/llchiclet.cpp
    port/llchicletbar.cpp
    port/cf_chiclet_model.cpp          # the chiclet bar as the renderer's (port/cf_chiclet_model.h)
    port/llsyswellwindow.cpp
    port/llsyswellitem.cpp
    port/llrecentpeople.cpp
    port/llimhandler.cpp
    port/llnotificationgrouphandler.cpp
    port/seams/llavataractions.cpp
    port/seams/llgroupactions.cpp
)
file(GLOB CF_PORT_HEADERS port/*.h port/seams/*.h)
# The About floater's "Parity with Second Life Viewer" (Firestorm's LL_VIEWER_VERSION_LL, BuildVersion.cmake)
file(STRINGS "${CF_INDRA_DIR}/newview/VIEWER_VERSION.txt" CF_VIEWER_VERSION_LL LIMIT_COUNT 1)
set_source_files_properties(port/llfloaterabout.cpp PROPERTIES COMPILE_DEFINITIONS "LL_VIEWER_VERSION_LL=\"${CF_VIEWER_VERSION_LL}\"")
add_library(cf_port OBJECT ${CF_PORT_SOURCES} ${CF_PORT_HEADERS})
target_include_directories(cf_port PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/port"
    "${CMAKE_CURRENT_SOURCE_DIR}/port/seams"
    "${CF_INDRA_DIR}/llprimitive"
    "${CF_INDRA_DIR}/llrender"      # LLVertexBuffer / LLStrider / LLRender enums (batched geometry; no GL linked)
    "${CF_INDRA_DIR}/llcharacter"
    "${CF_INDRA_DIR}/llinventory"
    "${CF_INDRA_DIR}/llappearance"
    "${CF_INDRA_DIR}/llwebrtc")     # llwebrtc.h (port/llvoicewebrtc.cpp; llwebrtc.dll is linked by libcrystalfrost_core)
target_link_libraries(cf_port PRIVATE ${CF_UPSTREAM_MODULES} cf_llappearance cf_llaudio)
target_precompile_headers(cf_port REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
# The DLL Unity loads.
# ---------------------------------------------------------------------------
# Two DLLs (see client/cf_core.h for why):
#   libcrystalfrost.dll       - the public C API Unity loads; no Firestorm code.
#   libcrystalfrost_core.dll  - all Firestorm code; loaded by the network thread.
set(CF_CORE_SOURCES
    client/cf_core.cpp
    client/cf_event_queue.cpp
    client/cf_http.cpp
    client/cf_json.cpp
    client/cf_settings_bridge.cpp  # the settings the renderer applies (cf_settings_claim)
    client/cf_sky_draw.cpp         # the WindLight/EEP sky as recorded draws (cf_sky_get_frame)
    client/cf_probes.cpp           # the reflection probes for the renderer (cf_probe_get_frame)
    client/cf_rlv_overlay.cpp      # RLVa @setoverlay for the renderer (cf_rlv_overlay_get_frame)
    client/cf_memory_stats.cpp     # memory counters for the renderer's debug overlay (cf_memory_get_stats)
    client/cf_session.cpp
    client/cf_terrain.cpp
    client/cf_textures.cpp
    client/cf_composition.cpp
    client/cf_bake_raster.cpp      # the CPU raster the agent's avatar compositing draws into (legacy bakes)
    client/cf_noise.cpp   # wraps unmodified newview/noise.cpp
    client/cf_terrain_materials.cpp
    client/cf_skeleton.cpp         # avatar skeleton definition (CF_EVENT_AVATAR_SKELETON, joint indices)
    client/cf_appearance.cpp       # system body definitions (CF_EVENT_AVATAR_MESHES, morph order)
    client/cf_render_emit.cpp      # render bridge: drawables -> renderer events
    client/cf_particles.cpp        # particle sources for the renderer (CF_EVENT_PARTICLE_*)
    client/cf_hover_text_emit.cpp  # llSetText hover text for the renderer (CF_EVENT_HOVER_TEXT)
    client/cf_audio.cpp            # the audio engine's back end: sounds for the renderer (CF_EVENT_SOUND*)
    client/cf_voice.cpp            # voice for the renderer (cf_voice_command, cf_voice_get_state, CF_EVENT_VOICE_*)
    client/cf_animation_emit.cpp   # renderer animation (cf_set_animation_control(1)): motion commands, assets
    client/cf_port_services.cpp    # materials, PBR materials, texture source for the ported classes
    client/cf_ui.cpp               # Firestorm's UI (llui) start-up
    client/cf_ui_bridge.cpp        # UI bridge: widget snapshots out, input in (CF_EVENT_UI_VIEW, cf_ui_input)
    client/cf_coro.cpp             # the library's coroutines: uncaught exceptions to the frame loop
    client/cf_camera_mirror.cpp    # the renderer camera (cf_set_camera_control(2)): adopt, report, world facts
    client/cf_tick_timing.cpp      # where the library frame's time goes (CF_EVENT_LIBRARY_TIMING)
    client/cf_msgapi.cpp           # API 65: template messages as JSON for the client (cf_msg_*)
    client/cf_media_bridge.cpp     # API 67: the C# media code's native half (cf_media_*)
    client/cf_inventory_bridge.cpp # API 70: the C# LLInventoryModel mirror's native half (cf_inventory_*)
    client/cf_wearable_bridge.cpp  # API 71: the C# appearance editor's native half (cf_wearable_*)
    client/cf_outfit_bridge.cpp    # API 72: the C# outfit logic's native half (seams, passive wearable store, snapshots)
    client/cf_teleport_bridge.cpp  # API 65: the C# teleport code's native half (cf_teleport_*, cf_agent_snapshot)
    third_party/bc7enc_rdo/rgbcx.cpp  # BC1/BC3 encoder (MIT / public domain)
    client/cf_gltf.cpp    # tinygltf implementation
    # Ported Firestorm newview code (copied, bodies verbatim, cuts marked).
    port/cf_settings.cpp
    # Unmodified llprimitive sources (individually, skipping llmodel /
    # lldaeloader / llmodelloader, which need COLLADA and llrender).
    "${CF_INDRA_DIR}/llprimitive/llgltfmaterial.cpp"
    "${CF_INDRA_DIR}/llprimitive/llprimitive.cpp"
    "${CF_INDRA_DIR}/llprimitive/llvolumemessage.cpp"
    "${CF_INDRA_DIR}/llprimitive/lltextureentry.cpp"
    "${CF_INDRA_DIR}/llprimitive/llmediaentry.cpp"
    "${CF_INDRA_DIR}/llprimitive/llmaterial.cpp"
    "${CF_INDRA_DIR}/llprimitive/llmaterialid.cpp"
    "${CF_INDRA_DIR}/llprimitive/lltextureanim.cpp"
    "${CF_INDRA_DIR}/llprimitive/llprimtexturelist.cpp"
    "${CF_INDRA_DIR}/llprimitive/material_codes.cpp"
    "${CF_INDRA_DIR}/llprimitive/llmaterialtable.cpp"
    "${CF_INDRA_DIR}/llprimitive/llmodel.cpp"   # LLMeshSkinInfo (mesh skins)
)
set(CF_CORE_HEADERS
    include/libcrystalfrost.h
    client/cf_core.h
    client/cf_event_queue.h
    client/cf_http.h
    client/cf_json.h
    client/cf_login.h
    client/cf_session.h
    client/cf_region.h
    client/cf_terrain.h
    client/cf_textures.h
    client/cf_composition.h
    client/cf_terrain_materials.h
    client/cf_skeleton.h
    client/cf_appearance.h
    client/cf_render_emit.h
    client/cf_animation_emit.h
    client/cf_audio.h
    client/cf_port_services.h
    client/cf_ui.h
    client/cf_camera_mirror.h
    client/cf_object_keys.h
    client/cf_tick_timing.h
    port/cf_settings.h
)

# System avatar body meshes (all LODs).
file(GLOB CF_CHARACTER_MESHES "${CF_INDRA_DIR}/newview/character/*.llm")
# The layer masks and alpha images the agent's avatar compositing loads (LLTexLayerStaticImageList, legacy bakes).
file(GLOB CF_CHARACTER_IMAGES "${CF_INDRA_DIR}/newview/character/*.tga")

add_library(libcrystalfrost_core SHARED ${CF_CORE_SOURCES} ${CF_CORE_HEADERS})
set_target_properties(libcrystalfrost_core PROPERTIES OUTPUT_NAME "libcrystalfrost_core")
target_include_directories(libcrystalfrost_core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/client"
    "${CMAKE_CURRENT_SOURCE_DIR}/port"
    "${CF_INDRA_DIR}/llprimitive"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bc7enc_rdo")
target_compile_definitions(libcrystalfrost_core PRIVATE CF_BUILDING_CORE=1)
# Only the files that use newview sources get newview on their include path.
set_source_files_properties(
    client/cf_noise.cpp
    client/cf_composition.cpp
    PROPERTIES INCLUDE_DIRECTORIES "${CF_INDRA_DIR}/newview")
# The files that drive the ported object layer see its headers (port/seams stand in for newview's).
set_source_files_properties(
    client/cf_session.cpp
    client/cf_render_emit.cpp
    client/cf_particles.cpp
    client/cf_hover_text_emit.cpp
    client/cf_audio.cpp
    client/cf_voice.cpp
    client/cf_animation_emit.cpp
    client/cf_port_services.cpp
    client/cf_ui.cpp
    client/cf_ui_bridge.cpp
    client/cf_settings_bridge.cpp
    client/cf_sky_draw.cpp
    client/cf_probes.cpp
    client/cf_rlv_overlay.cpp
    client/cf_memory_stats.cpp
    client/cf_camera_mirror.cpp
    client/cf_msgapi.cpp
    client/cf_teleport_bridge.cpp
    client/cf_media_bridge.cpp
    client/cf_inventory_bridge.cpp
    client/cf_wearable_bridge.cpp
    client/cf_outfit_bridge.cpp
    client/cf_bake_raster.cpp
    PROPERTIES INCLUDE_DIRECTORIES
        "${CMAKE_CURRENT_SOURCE_DIR}/port/seams;${CF_INDRA_DIR}/llcharacter;${CF_INDRA_DIR}/llinventory;${CF_INDRA_DIR}/llappearance")
target_link_libraries(libcrystalfrost_core PRIVATE ${CF_UPSTREAM_MODULES} cf_llappearance cf_llui cf_llaudio cf_port llwebrtc)

# Runtime data loaded from beside the DLLs (or cf_config.data_dir).
add_custom_command(TARGET libcrystalfrost_core POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_ROOT_DIR}/scripts/messages/message_template.msg"
            "${CF_INDRA_DIR}/newview/app_settings/message.xml"
            "${AUTOBUILD_INSTALL_DIR}/ca-bundle.crt"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
    # OpenJPEG ships as a DLL in Firestorm's prebuilt; it loads from beside the core.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ARCH_PREBUILT_DIRS_RELEASE}/openjp2.dll"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
    # llwebrtc.dll (voice) loads from beside the core too.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:llwebrtc>"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
    # Firestorm's default settings (gSavedSettings, gSavedPerAccountSettings) under app_settings/.
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/newview/app_settings/settings.xml"
            "${CF_INDRA_DIR}/newview/app_settings/settings_per_account.xml"
            "${CF_INDRA_DIR}/newview/app_settings/settings_firestorm.xml"
            "${CF_INDRA_DIR}/newview/app_settings/key_bindings.xml"
            "${CF_INDRA_DIR}/newview/app_settings/ignorable_dialogs.xml"
            "${CF_INDRA_DIR}/newview/app_settings/commands.xml"
            "${CF_INDRA_DIR}/newview/app_settings/emoji_groups.xml"
            "${CF_INDRA_DIR}/newview/app_settings/trees.xml"
            "${CF_INDRA_DIR}/newview/app_settings/grass.xml"
            "${CF_INDRA_DIR}/newview/app_settings/graphic_preset_controls.xml"  # LLPresetsManager: the graphic presets' settings
            "${CF_INDRA_DIR}/newview/app_settings/cloud.xml"        # LLVOAvatar::initCloud(): the loading cloud particles
            "${CMAKE_CURRENT_SOURCE_DIR}/data/grids.xml"            # Killer Frost's grid list (fsgridhandler's grids.xml)
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_ossl.xml"     # the script editor's OpenSim functions
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_aa.xml"       # (LLScriptLibrary, LLScriptEdCore::processKeywords)
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_preproc.xml"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings"
    # LLSyntaxDefCache's default LSL / Luau definitions (keywords_lsl_default.xml, keywords_lua_default.xml) come from
    # Linden's lsl_definitions 3p package (CF_LSL_DEFINITIONS); without it, copy them by hand into app_settings
    # (as the fonts are), else the script editors highlight nothing until the region sends its definitions.
    # LLPresetsManager::createDefaultCameraPreset: the camera presets' templates (app_settings/camera/*.xml)
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CF_INDRA_DIR}/newview/app_settings/camera"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/camera"
    # Avatar definitions (skeleton, appearance, system meshes) under character/.
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:libcrystalfrost_core>/character"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/newview/character/avatar_skeleton.xml"
            "${CF_INDRA_DIR}/newview/character/avatar_lad.xml"
            ${CF_CHARACTER_MESHES}
            ${CF_CHARACTER_IMAGES}
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/character"
    # The UI definitions (XUI, English) and art of Firestorm's default skin and the "firestorm" skin over it
    # (Firestorm's default: SkinCurrent "firestorm", theme "grey" = no theme folder). The renderer reads them.
    # The art is Linden Lab's under CC BY-SA 3.0: its notice travels with it.
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CF_INDRA_DIR}/newview/skins/default/xui/en"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins/default/xui/en"
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CF_INDRA_DIR}/newview/skins/default/textures"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins/default/textures"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/newview/skins/default/colors.xml"
            "${CF_INDRA_DIR}/newview/skins/default/toolbars.xml"
            "${CF_INDRA_DIR}/newview/skins/default/default_languages.xml"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins/default"
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CF_INDRA_DIR}/newview/skins/firestorm"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins/firestorm"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/../doc/LICENSE-logos.txt"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/newview/skins/skins.xml"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins"
    # Brand the copies (never Firestorm's files): shown text says "Killer Frost" instead of "Firestorm".
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/brand_skins.py"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins"
    # ...and the settings' descriptions shown in Debug Settings.
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/brand_skins.py" --settings
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings")

add_library(libcrystalfrost SHARED client/cf_api.cpp include/libcrystalfrost.h client/cf_core.h)
set_target_properties(libcrystalfrost PROPERTIES OUTPUT_NAME "libcrystalfrost")
target_include_directories(libcrystalfrost
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_compile_definitions(libcrystalfrost PRIVATE CF_BUILDING_DLL=1)
# Loaded at runtime with LoadLibrary, but always build it alongside.
add_dependencies(libcrystalfrost libcrystalfrost_core)

# ---------------------------------------------------------------------------
# cftest: console harness (login, connect, stay, logout).
# ---------------------------------------------------------------------------
add_executable(cftest tools/cftest/cftest.cpp)
target_link_libraries(cftest PRIVATE libcrystalfrost)
set_target_properties(cftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:libcrystalfrost>")

# ---------------------------------------------------------------------------
# Optional 3p data (downloaded by Prebuilt.cmake from autobuild.xml's URLs, so off by default).
# ---------------------------------------------------------------------------
if (CF_HUNSPELL)
    # llspellcheck.cpp reads app_settings/dictionaries (LLSpellChecker::getDictionaryAppPath)
    add_custom_command(TARGET libcrystalfrost_core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                "${AUTOBUILD_INSTALL_DIR}/dictionaries"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/dictionaries")
endif ()
# Voice on OpenSim (Vivox / FreeSWITCH grids): Linden's slvoice package, as Firestorm's OPENSIM build
# (ViewerMiscLibs.cmake). SLVoice.exe and its DLLs go to the data directory (llvoicevivox.cpp CF-DEVIATION), with
# Vivox's licence text (VivoxAUP.txt) as viewer_manifest.py ships it.
if (OPENSIM)
    use_prebuilt_binary(slvoice)
    add_custom_command(TARGET libcrystalfrost_core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${AUTOBUILD_INSTALL_DIR}/bin/release/SLVoice.exe"
                "${AUTOBUILD_INSTALL_DIR}/lib/release/vivoxsdk_x64.dll"
                "${AUTOBUILD_INSTALL_DIR}/lib/release/ortp_x64.dll"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${AUTOBUILD_INSTALL_DIR}/LICENSES/vivox_licenses.txt"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/VivoxAUP.txt")
endif ()
option(CF_LSL_DEFINITIONS "Script editors: copy Linden's lsl_definitions package (the default LSL / Luau syntax) into app_settings" OFF)
if (CF_LSL_DEFINITIONS)
    # not upstream's LSLDefinitions.cmake: it writes the files into indra/newview/app_settings
    use_prebuilt_binary(lsl_definitions)
    add_custom_command(TARGET libcrystalfrost_core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
                "${AUTOBUILD_INSTALL_DIR}/lsl_definitions/lsl_keywords.xml"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/keywords_lsl_default.xml"
        COMMAND ${CMAKE_COMMAND} -E copy
                "${AUTOBUILD_INSTALL_DIR}/lsl_definitions/lua_keywords.xml"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/keywords_lua_default.xml")
endif ()
