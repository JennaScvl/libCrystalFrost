# -*- cmake -*-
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
# ---------------------------------------------------------------------------
set(ADDRESS_SIZE 64)
set(AUTOBUILD_ADDRSIZE_ENV "64" CACHE STRING "")
set(AUTOBUILD_PLATFORM_ENV "windows64" CACHE STRING "")
set(CF_COMMON_DEFINES "/DLL_WINDOWS=1 /DUNICODE /D_UNICODE /DWINVER=0x0A00 /D_WIN32_WINNT=0x0A00 /D_SECURE_STL=0")
set(LL_BUILD_RELEASE_ENV
    "/O2 /Ob2 /GR /Zi /DLL_RELEASE=1 /DLL_RELEASE_FOR_DOWNLOAD=1 /DNDEBUG /D_HAS_ITERATOR_DEBUGGING=0 ${CF_COMMON_DEFINES}"
    CACHE STRING "")
set(LL_BUILD_RELWITHDEBINFO_ENV
    "/O2 /Ob2 /Oy- /GR /Zi /DLL_RELEASE=1 /DLL_RELEASE_FOR_DOWNLOAD=1 /DNDEBUG ${CF_COMMON_DEFINES}"
    CACHE STRING "")
set(VIEWER_CHANNEL "libcrystalfrost")
set(USE_PRECOMPILED_HEADERS ON CACHE BOOL "" FORCE)
set(LL_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_MEDIA_PLUGINS OFF CACHE BOOL "" FORCE)
if (NOT CF_WARNINGS_AS_ERRORS)
    set(VS_DISABLE_FATAL_WARNINGS ON)
endif ()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_SOURCE_DIR "${CF_INDRA_DIR}")
set(COMMON_CMAKE_DIR "${CF_INDRA_DIR}/cmake")

set(CMAKE_MODULE_PATH "${CF_CMAKE_DIR}" "${CF_INDRA_DIR}/cmake")

include(Variables)
include(00-Common)
include(Prebuilt)

option(OPENSIM "OpenSim support" ON)
if (OPENSIM)
  add_compile_definitions(OPENSIM)
  message(STATUS "Compiling with OpenSim support")
endif (OPENSIM)

use_prebuilt_binary(glm)
use_prebuilt_binary(glext)
include(LLCA)
include(TinyGLTF)
include(FreeType)

# ---------------------------------------------------------------------------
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
    llcharacter
    llinventory
    llphysicsextensionsos
)
add_subdirectory("${CF_INDRA_DIR}/llwebrtc" "${CMAKE_BINARY_DIR}/indra/llwebrtc")
add_subdirectory("${CF_INDRA_DIR}/llprecompiled" "${CMAKE_BINARY_DIR}/indra/llprecompiled")
foreach (_module ${CF_UPSTREAM_MODULES})
    add_subdirectory("${CF_INDRA_DIR}/${_module}" "${CMAKE_BINARY_DIR}/indra/${_module}")
endforeach ()

target_include_directories(llprecompiled PRIVATE "${CF_INDRA_DIR}/llmath")
target_include_directories(llcommon PRIVATE "${CF_INDRA_DIR}/llmath")

# ---------------------------------------------------------------------------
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
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/port")
target_link_libraries(cf_llappearance PUBLIC
    llcharacter llinventory llimage llfilesystem llmath llxml llmessage llcorehttp llcommon)
target_precompile_headers(cf_llappearance REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
include(Audio)
add_library(cf_llaudio STATIC
    "${CF_INDRA_DIR}/llaudio/llaudioengine.cpp"
    "${CF_INDRA_DIR}/llaudio/lllistener.cpp"
    "${CF_INDRA_DIR}/llaudio/llaudiodecodemgr.cpp"
    "${CF_INDRA_DIR}/llaudio/llvorbisencode.cpp")
target_include_directories(cf_llaudio PUBLIC "${CF_INDRA_DIR}/llaudio")
target_link_libraries(cf_llaudio PUBLIC llcommon llmath llmessage llfilesystem ll::vorbis)
target_precompile_headers(cf_llaudio REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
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
list(APPEND CF_LLUI_SOURCES
    "${CF_INDRA_DIR}/llwindow/llkeyboard.cpp"
    "${CF_INDRA_DIR}/llwindow/llkeyboardheadless.cpp"
    "${CF_INDRA_DIR}/llwindow/llwindowheadless.cpp"
    "${CF_INDRA_DIR}/llwindow/llmousehandler.cpp"
    "${CF_INDRA_DIR}/llwindow/llcursortypes.cpp"
    "${CF_INDRA_DIR}/llwindow/llwindowcallbacks.cpp"
    "${CF_INDRA_DIR}/llrender/lluiimage.cpp"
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
target_include_directories(cf_llui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_link_libraries(cf_llui PUBLIC
    llinventory llimage llfilesystem llmath llxml llmessage llcorehttp llcommon ll::freetype)
target_precompile_headers(cf_llui REUSE_FROM llprecompiled)
if (CF_HUNSPELL)
    include(Hunspell)
    target_link_libraries(cf_llui PUBLIC ll::hunspell)
    target_compile_definitions(cf_llui PRIVATE CF_HUNSPELL=1)
endif ()

# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
set(CF_PORT_SOURCES
    port/llviewerobject.cpp
    port/llviewerpartsource.cpp
    port/llviewerpartsim.cpp
    port/llhudobject.cpp
    port/llhudeffect.cpp
    port/llhudeffecttrail.cpp
    port/llhudmanager.cpp
    port/lggbeammaps.cpp
    port/lggbeamscolors.cpp
    port/cf_llvertexbuffer.cpp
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
    port/llagentwearablesfetch.cpp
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
    port/llviewertexturelist.cpp
    port/cf_ui_pixels.cpp
    port/fsslurl.cpp
    port/fsgridhandler.cpp
    port/lfsimfeaturehandler.cpp
    port/fsworldmapmessage.cpp
    port/llsecapi.cpp
    port/llsechandler_basic.cpp
    port/llmachineid.cpp
    port/llhasheduniqueid.cpp
    port/lllogininstance.cpp
    port/lllogin.cpp
    port/llxmlrpclistener.cpp
    port/llxmlrpctransaction.cpp
    port/fspanellogin.cpp
    port/cf_startup_login.cpp
    port/fskeywords.cpp
    port/lggcontactsets.cpp
    port/fscommon.cpp
    port/fsexportperms.cpp
    port/cf_avatar_export.cpp
    port/cf_avatar_import.cpp
    port/llviewerchat.cpp
    port/fsconsoleutils.cpp
    port/llnotificationmanager.cpp
    port/llfloaterimnearbychathandler.cpp
    port/llcommunicationchannel.cpp
    port/llnotificationhandlerutil.cpp
    port/llnotificationscripthandler.cpp
    port/llnotificationofferhandler.cpp
    port/llnotificationalerthandler.cpp
    port/llscriptfloater.cpp
    port/seams/llscreenchannel.cpp
    port/cf_notify_bridge.cpp
    port/cf_script_messages.cpp
    port/llautoreplace.cpp
    port/lloutputmonitorctrl.cpp
    port/fsnearbychatcontrol.cpp
    port/fsnearbychatvoicemonitor.cpp
    port/fsnearbychathub.cpp
    port/fsfloaternearbychat.cpp
    port/cf_ui_model.cpp
    port/cf_chat_model.cpp
    port/seams/llfloateremojipicker.cpp
    port/lllogchat.cpp
    port/llfloatersearchreplace.cpp
    port/llpreview.cpp
    port/llpreviewnotecard.cpp
    port/llpreviewscript.cpp
    port/llscripteditor.cpp
    port/llsyntaxid.cpp
    port/llviewertexteditor.cpp
    port/fslslpreprocviewer.cpp
    port/fsscriptlibrary.cpp
    port/fslslpreproc.cpp
    port/llexternaleditor.cpp
    port/llscripteditorws.cpp
    port/llpublishedobjectmgr.cpp
    port/llfloatergotoline.cpp
    port/llfloaterscriptedprefs.cpp
    port/llfloaterscriptdebug.cpp
    port/llfloaterscriptrecover.cpp
    port/llviewerhelp.cpp
    port/llviewerhelputil.cpp
    port/cf_preview_model.cpp
    port/llfloatersettingsdebug.cpp
    port/llfloatermap.cpp
    port/llnetmap.cpp
    port/llviewerparceloverlay.cpp
    port/seams/llsurface.cpp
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
    port/llfloatercolorpicker.cpp
    port/cf_colorpicker_model.cpp
    port/cf_texturepicker_model.cpp
    port/cf_folder_rows.cpp
    port/cf_inventory_model.cpp
    port/cf_upload_model.cpp
    port/cf_popup_mirror.cpp
    port/cf_file_picker.cpp
    port/llfloaternamedesc.cpp
    port/llfloaterimagepreview.cpp
    port/llfloaterbvhpreview.cpp
    port/lluiavatar.cpp
    port/lluploaddialog.cpp
    port/llviewermenufile.cpp
    port/cf_dnd_give.cpp
    port/cf_dnd_model.cpp
    port/llpanelemojicomplete.cpp
    port/llstylemap.cpp
    port/NACLantispam.cpp
    port/lltoolbarview.cpp
    port/cf_toolbar_model.cpp
    port/cf_streamtitle_model.cpp
    port/cf_menubar_model.cpp
    port/cf_context_menu_model.cpp
    port/cf_progress_model.cpp
    port/cf_view_mirror.cpp
    port/cf_statusbar_model.cpp
    port/cf_navbar_model.cpp
    port/llnavigationbar.cpp
    port/lllocationinputctrl.cpp
    port/llurllineeditorctrl.cpp
    port/llsearchcombobox.cpp
    port/llfavoritesbar.cpp
    port/llteleporthistory.cpp
    port/llteleporthistorystorage.cpp
    port/lllocationhistory.cpp
    port/lllandmarkactions.cpp
    port/cf_pulldown_model.cpp
    port/llpanelpulldown.cpp
    port/llpanelvolumepulldown.cpp
    port/llpanelpresetscamerapulldown.cpp
    port/llpanelpresetspulldown.cpp
    port/llpanelnearbymedia.cpp
    port/llpresetsmanager.cpp
    port/llfloatercamera.cpp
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
    port/cf_teleport_messages.cpp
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
    port/lltooldraganddrop.cpp
    port/seams/pipeline.cpp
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
    port/llvoiceclient.cpp
    port/llvoicewebrtc.cpp
    port/llnearbyvoicemoderation.cpp
    port/llpanelvoicedevicesettings.cpp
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
    port/cf_viewer_media_mirror.cpp
    port/cf_web_floaters.cpp
    port/llmoveview.cpp
    port/llfloaterpreference.cpp
    port/cf_prefs_model.cpp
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
    port/cf_profile_model.cpp
    port/llfloaterpay.cpp
    port/cf_group_widgets.cpp
    port/cf_group_model.cpp
    port/cf_group_roles.cpp
    port/cf_group_windows.cpp
    port/cf_model_window.cpp
    port/fsfloatersearch.cpp
    port/llfloateravatarpicker.cpp
    port/lleventnotifier.cpp
    port/llsearchhistory.cpp
    port/fsgrouptitleregionmgr.cpp
    port/llproductinforequest.cpp
    port/llagentbenefits.cpp
    port/llgiveinventory.cpp
    port/llvoinventorylistener.cpp
    port/cf_money_messages.cpp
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
    port/cf_hover_text.cpp
    port/cf_object_description.cpp
    port/cf_object_tools.cpp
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
    port/cf_build_model.cpp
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
    port/cf_manip_model.cpp
    port/cf_select_rect.cpp
    port/cf_manip_rotate.cpp
    port/cf_manip_scale.cpp
    port/cf_sent_transforms.cpp
    port/llpanelobjectinventory.cpp
    port/seams/llfloaterobjectweights.cpp
    port/llaudiosourcevo.cpp
    port/lldeferredsounds.cpp
    port/cf_sound_messages.cpp
    port/seams/lltoolbrush.cpp
    port/seams/llvotree.cpp
    port/seams/llmaterialeditor.cpp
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
    port/fsparticipantlist.cpp
    port/fsfloatervoicecontrols.cpp
    port/llfloatervoicevolume.cpp
    port/llinspect.cpp
    port/llspeakingindicatormanager.cpp
    port/cf_voice_model.cpp
    port/llavatarlist.cpp
    port/llavatarlistitem.cpp
    port/llchiclet.cpp
    port/llchicletbar.cpp
    port/cf_chiclet_model.cpp
    port/llsyswellwindow.cpp
    port/llsyswellitem.cpp
    port/llrecentpeople.cpp
    port/llimhandler.cpp
    port/llnotificationgrouphandler.cpp
    port/seams/llavataractions.cpp
    port/seams/llgroupactions.cpp
)
file(GLOB CF_PORT_HEADERS port/*.h port/seams/*.h)
add_library(cf_port OBJECT ${CF_PORT_SOURCES} ${CF_PORT_HEADERS})
target_include_directories(cf_port PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/port"
    "${CMAKE_CURRENT_SOURCE_DIR}/port/seams"
    "${CF_INDRA_DIR}/llprimitive"
    "${CF_INDRA_DIR}/llrender"
    "${CF_INDRA_DIR}/llcharacter"
    "${CF_INDRA_DIR}/llinventory"
    "${CF_INDRA_DIR}/llappearance"
    "${CF_INDRA_DIR}/llwebrtc")
target_link_libraries(cf_port PRIVATE ${CF_UPSTREAM_MODULES} cf_llappearance cf_llaudio)
target_precompile_headers(cf_port REUSE_FROM llprecompiled)

# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
set(CF_CORE_SOURCES
    client/cf_core.cpp
    client/cf_event_queue.cpp
    client/cf_http.cpp
    client/cf_json.cpp
    client/cf_settings_bridge.cpp
    client/cf_sky_draw.cpp
    client/cf_probes.cpp
    client/cf_rlv_overlay.cpp
    client/cf_memory_stats.cpp
    client/cf_session.cpp
    client/cf_terrain.cpp
    client/cf_textures.cpp
    client/cf_composition.cpp
    client/cf_noise.cpp
    client/cf_terrain_materials.cpp
    client/cf_skeleton.cpp
    client/cf_appearance.cpp
    client/cf_render_emit.cpp
    client/cf_particles.cpp
    client/cf_hover_text_emit.cpp
    client/cf_audio.cpp
    client/cf_voice.cpp
    client/cf_animation_emit.cpp
    client/cf_port_services.cpp
    client/cf_ui.cpp
    client/cf_ui_bridge.cpp
    client/cf_coro.cpp
    client/cf_camera_mirror.cpp
    client/cf_tick_timing.cpp
    client/cf_msgapi.cpp
    client/cf_media_bridge.cpp
    client/cf_teleport_bridge.cpp
    third_party/bc7enc_rdo/rgbcx.cpp
    client/cf_gltf.cpp
    port/cf_settings.cpp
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
    "${CF_INDRA_DIR}/llprimitive/llmodel.cpp"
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

file(GLOB CF_CHARACTER_MESHES "${CF_INDRA_DIR}/newview/character/*.llm")

add_library(libcrystalfrost_core SHARED ${CF_CORE_SOURCES} ${CF_CORE_HEADERS})
set_target_properties(libcrystalfrost_core PROPERTIES OUTPUT_NAME "libcrystalfrost_core")
target_include_directories(libcrystalfrost_core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/client"
    "${CMAKE_CURRENT_SOURCE_DIR}/port"
    "${CF_INDRA_DIR}/llprimitive"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bc7enc_rdo")
target_compile_definitions(libcrystalfrost_core PRIVATE CF_BUILDING_CORE=1)
set_source_files_properties(
    client/cf_noise.cpp
    client/cf_composition.cpp
    PROPERTIES INCLUDE_DIRECTORIES "${CF_INDRA_DIR}/newview")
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
    PROPERTIES INCLUDE_DIRECTORIES
        "${CMAKE_CURRENT_SOURCE_DIR}/port/seams;${CF_INDRA_DIR}/llcharacter;${CF_INDRA_DIR}/llinventory;${CF_INDRA_DIR}/llappearance")
target_link_libraries(libcrystalfrost_core PRIVATE ${CF_UPSTREAM_MODULES} cf_llappearance cf_llui cf_llaudio cf_port llwebrtc)

add_custom_command(TARGET libcrystalfrost_core POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_ROOT_DIR}/scripts/messages/message_template.msg"
            "${CF_INDRA_DIR}/newview/app_settings/message.xml"
            "${AUTOBUILD_INSTALL_DIR}/ca-bundle.crt"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ARCH_PREBUILT_DIRS_RELEASE}/openjp2.dll"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:llwebrtc>"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>"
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
            "${CF_INDRA_DIR}/newview/app_settings/graphic_preset_controls.xml"
            "${CF_INDRA_DIR}/newview/app_settings/cloud.xml"
            "${CMAKE_CURRENT_SOURCE_DIR}/data/grids.xml"
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_ossl.xml"
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_aa.xml"
            "${CF_INDRA_DIR}/newview/app_settings/scriptlibrary_preproc.xml"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings"
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CF_INDRA_DIR}/newview/app_settings/camera"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/camera"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:libcrystalfrost_core>/character"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CF_INDRA_DIR}/newview/character/avatar_skeleton.xml"
            "${CF_INDRA_DIR}/newview/character/avatar_lad.xml"
            ${CF_CHARACTER_MESHES}
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/character"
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
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/brand_skins.py"
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/skins"
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/brand_skins.py" --settings
            "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings")

add_library(libcrystalfrost SHARED client/cf_api.cpp include/libcrystalfrost.h client/cf_core.h)
set_target_properties(libcrystalfrost PROPERTIES OUTPUT_NAME "libcrystalfrost")
target_include_directories(libcrystalfrost
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/client")
target_compile_definitions(libcrystalfrost PRIVATE CF_BUILDING_DLL=1)
add_dependencies(libcrystalfrost libcrystalfrost_core)

# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
add_executable(cftest tools/cftest/cftest.cpp)
target_link_libraries(cftest PRIVATE libcrystalfrost)
set_target_properties(cftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:libcrystalfrost>")

# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
if (CF_HUNSPELL)
    add_custom_command(TARGET libcrystalfrost_core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                "${AUTOBUILD_INSTALL_DIR}/dictionaries"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/dictionaries")
endif ()
option(CF_LSL_DEFINITIONS "Script editors: copy Linden's lsl_definitions package (the default LSL / Luau syntax) into app_settings" OFF)
if (CF_LSL_DEFINITIONS)
    use_prebuilt_binary(lsl_definitions)
    add_custom_command(TARGET libcrystalfrost_core POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
                "${AUTOBUILD_INSTALL_DIR}/lsl_definitions/lsl_keywords.xml"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/keywords_lsl_default.xml"
        COMMAND ${CMAKE_COMMAND} -E copy
                "${AUTOBUILD_INSTALL_DIR}/lsl_definitions/lua_keywords.xml"
                "$<TARGET_FILE_DIR:libcrystalfrost_core>/app_settings/keywords_lua_default.xml")
endif ()
