/*
 * libcrystalfrost - the media bridge: see cf_media_bridge.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "cf_media_bridge.h"

#include <chrono>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#include <boost/json.hpp>
#include "cf_http.h"
#include "cf_coro.h"
#include "llcorehttputil.h"
#include "cf_json.h"
#include "cf_latest.h"
#include "cf_mpsc.h"
#include "cf_msgapi.h"      // PollQueue
#include "llsdjson.h"       // LlsdFromJson

#include "llagent.h"
#include "llparcel.h"
#include "llpermissions.h"
#include "llselectmgr.h"
#include "lltextureentry.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llvoavatar.h"
#include "llvoavatarself.h"
#include "llvovolume.h"
#include "llviewermediafocus.h"
#include "llviewermedia.h"
#include "lldrawable.h"
#include "llface.h"
#include "llviewerobjectlist.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llworld.h"
#include "llfloatertools.h"
#include "llweb.h"

namespace cf
{
namespace media_bridge
{
namespace
{
    namespace json = boost::json;

    // ---- events (library thread -> the client) ----
    PollQueue gEvents("cf_media_poll", 16384);

    // ---- ops (any thread -> library thread) ----
    MpscList<std::string> gOps;

    // ---- snapshot ----
    struct Snapshot
    {
        uint32_t    serial = 0;
        std::string json;
    };
    LatestValue<Snapshot> gSnapshot;
    std::string           gLastSnapshotBody;
    uint32_t              gSnapshotSerial = 0;
    std::chrono::steady_clock::time_point gLastBuild;

    // library thread: the objects that have (or had) media, for the snapshot's per-frame state
    std::map<LLUUID, LLPointer<LLVOVolume>> gObjects;
    // library thread: the settings the client watches
    std::set<std::string> gWatchedSettings;
    // library thread: the C# face table (media_faces) and the impls it names
    std::map<LLUUID, std::map<S32, FaceMedia>> gFaceTable;
    std::map<LLUUID, int> gImplRefs;   // media id -> faces whose row says has_impl

    void dropRows(std::map<LLUUID, std::map<S32, FaceMedia>>::iterator it)
    {
        for (const auto& row : it->second)
        {
            if (row.second.has_impl && --gImplRefs[row.second.media_id] <= 0)
            {
                gImplRefs.erase(row.second.media_id);
            }
        }
        gFaceTable.erase(it);
    }

    // library thread: the faces the C# media code shows media on (face_media), kept so a rebuilt face gets it back
    std::map<std::pair<LLUUID, S32>, LLUUID> gFaceMedia;

    const json::value* field(const json::object& o, const char* name);
    std::string getStr(const json::object& o, const char* name);

    // LLViewerMediaTexture::addMediaToFace / removeMediaFromFace -> switchTexture (llviewertexture.cpp), for one face
    void applyFaceMedia(LLVOVolume* vobj, S32 face, const LLUUID& media_id)
    {
        if (!vobj || vobj->isDead() || vobj->mDrawable.isNull() || face < 0 || face >= vobj->mDrawable->getNumFaces())
        {
            return;
        }
        LLFace* facep = vobj->mDrawable->getFace(face);
        if (!facep)
        {
            return;
        }
        if (media_id.notNull())
        {
            LLViewerMediaTexture* media = LLViewerMediaTexture::getMediaTexture(media_id);
            facep->setHasMedia(true);
            if (facep->getTexture() != media)
            {
                facep->switchTexture(LLRender::DIFFUSE_MAP, media);
            }
            return;
        }
        facep->setHasMedia(false);
        LLViewerTexture* current = facep->getTexture();
        if (current && current->getType() == LLViewerTexture::MEDIA_TEXTURE)
        {
            // "switch to old textures"
            const LLTextureEntry* te = facep->getTextureEntry();
            if (te)
            {
                LLViewerTexture* tex = te->getID().notNull()
                    ? gTextureList.findImage(te->getID(), TEX_LIST_STANDARD) : nullptr;
                if (!tex)
                {
                    tex = LLViewerTextureManager::getFetchedTexture(te->getID());
                }
                if (tex)
                {
                    facep->switchTexture(LLRender::DIFFUSE_MAP, tex);
                }
            }
        }
    }

    // op media_faces{id, faces:[{face, media_id, auto_zoom, first_click_interact, has_impl, impl_has_media,
    // current_url, home_url}]}: the object's rows replace its old ones (no faces: none)
    void mediaFaces(const json::object& o)
    {
        LLUUID id(getStr(o, "id"));
        if (id.isNull())
        {
            return;
        }
        auto old = gFaceTable.find(id);
        if (old != gFaceTable.end())
        {
            dropRows(old);
        }
        const json::value* faces = field(o, "faces");
        if (!faces || !faces->is_array() || faces->as_array().empty())
        {
            return;
        }
        std::map<S32, FaceMedia>& rows = gFaceTable[id];
        for (const json::value& v : faces->as_array())
        {
            if (!v.is_object())
            {
                continue;
            }
            const json::object& r = v.as_object();
            const json::value* face_v = field(r, "face");
            if (!face_v || !face_v->is_number())
            {
                continue;
            }
            auto flag = [&r](const char* n)
            {
                const json::value* b = field(r, n);
                return b && b->is_bool() && b->as_bool();
            };
            FaceMedia row;
            row.media_id = LLUUID(getStr(r, "media_id"));
            row.auto_zoom = flag("auto_zoom");
            row.first_click_interact = flag("first_click_interact");
            row.has_impl = flag("has_impl");
            row.impl_has_media = flag("impl_has_media");
            row.current_url = getStr(r, "current_url");
            row.home_url = getStr(r, "home_url");
            if (row.has_impl)
            {
                ++gImplRefs[row.media_id];
            }
            rows[(S32)face_v->to_number<double>()] = std::move(row);
        }
    }

    void faceMedia(const json::object& o)
    {
        LLUUID id(getStr(o, "id"));
        const json::value* face_v = field(o, "face");
        const S32 face = face_v && face_v->is_number() ? (S32)face_v->to_number<double>() : -1;
        LLUUID media_id(getStr(o, "texture"));
        if (id.isNull() || face < 0)
        {
            return;
        }
        if (media_id.notNull())
        {
            gFaceMedia[{ id, face }] = media_id;
        }
        else
        {
            gFaceMedia.erase({ id, face });
        }
        applyFaceMedia(dynamic_cast<LLVOVolume*>(gObjectList.findObject(id)), face, media_id);
    }

    json::array vec3(const LLVector3& v)   { return json::array{ v.mV[0], v.mV[1], v.mV[2] }; }
    json::array vec3d(const LLVector3d& v) { return json::array{ v.mdV[0], v.mdV[1], v.mdV[2] }; }

    json::value fromLLSD(const LLSD& sd)
    {
        boost::system::error_code ec;
        json::value v = json::parse(cf::to_json(sd), ec);
        return ec ? json::value() : v;
    }

    void push(const json::object& o)
    {
        gEvents.push(json::serialize(o));
    }

    bool hasAnyMedia(const LLVOVolume* vobj)
    {
        if (!vobj->getMediaURL().empty())
        {
            return true;
        }
        const U8 count = vobj->getNumTEs();
        for (U8 i = 0; i < count; ++i)
        {
            const LLTextureEntry* te = vobj->getTE(i);
            if (te && te->hasMedia())
            {
                return true;
            }
        }
        return false;
    }

    std::string buildSnapshot()
    {
        json::object s;
        s["agent_id"] = gAgent.getID().asString();
        s["agent_pos_global"] = vec3d(gAgent.getPositionGlobal());
        const LLViewerCamera* camera = LLViewerCamera::getInstance();
        s["camera_pos_global"] = vec3d(gAgent.getPosGlobalFromAgent(camera->getOrigin()));
        s["camera_at"] = vec3(camera->getAtAxis());
        LLViewerRegion* agent_region = gAgent.getRegion();
        s["agent_region"] = agent_region ? std::to_string(agent_region->getHandle()) : std::string();
        // LLViewerMediaImpl::isObscured: the agent parcel's "obscure MOAP" flag
        LLParcel* agent_parcel = LLViewerParcelMgr::instanceExists() ? LLViewerParcelMgr::getInstance()->getAgentParcel()
                                                                     : nullptr;
        // LLPanelPrimMediaControls::updateShape hides the controls while the build tools are up
        s["floater_tools_visible"] = gFloaterTools && gFloaterTools->getVisible();
        s["has_agent_parcel"] = agent_parcel != nullptr;
        s["agent_parcel_obscure_moap"] = agent_parcel ? agent_parcel->getObscureMOAP() : false;
        // LLViewerParcelMedia::update / play read the agent parcel's media fields
        if (agent_parcel)
        {
            json::object p;
            p["local_id"] = agent_parcel->getLocalID();
            p["media_url"] = agent_parcel->getMediaURL();
            p["media_desc"] = agent_parcel->getMediaDesc();
            p["media_type"] = agent_parcel->getMediaType();
            p["media_id"] = agent_parcel->getMediaID().asString();
            p["media_width"] = agent_parcel->getMediaWidth();
            p["media_height"] = agent_parcel->getMediaHeight();
            p["media_auto_scale"] = (S32)agent_parcel->getMediaAutoScale();
            p["media_loop"] = (S32)agent_parcel->getMediaLoop();
            p["media_current_url"] = agent_parcel->getMediaCurrentURL();
            p["media_allow_navigate"] = (S32)agent_parcel->getMediaAllowNavigate();
            p["media_url_timeout"] = agent_parcel->getMediaURLTimeout();
            p["media_prevent_camera_zoom"] = (S32)agent_parcel->getMediaPreventCameraZoom();
            p["music_url"] = agent_parcel->getMusicURL();
            p["name"] = agent_parcel->getName();
            s["agent_parcel"] = std::move(p);
        }
        else
        {
            s["agent_parcel"] = nullptr;
        }

        // The capabilities LLMediaDataClientObject::getCapabilityUrl asks each object's region for
        json::object regions;
        if (LLWorld::instanceExists())
        {
            for (LLViewerRegion* region : LLWorld::getInstance()->getRegionList())
            {
                if (!region)
                {
                    continue;
                }
                json::object r;
                r["ObjectMedia"] = region->getCapability("ObjectMedia");
                r["ObjectMediaNavigate"] = region->getCapability("ObjectMediaNavigate");
                r["caps_received"] = region->capabilitiesReceived();
                regions[std::to_string(region->getHandle())] = std::move(r);
            }
        }
        s["regions"] = std::move(regions);

        // The per-frame object state LLViewerMedia / LLViewerMediaImpl read (interest, parcel, selection)
        json::object objects;
        LLViewerParcelMgr* parcels = LLViewerParcelMgr::instanceExists() ? LLViewerParcelMgr::getInstance() : nullptr;
        for (auto it = gObjects.begin(); it != gObjects.end();)
        {
            LLVOVolume* vobj = it->second.get();
            if (!vobj || vobj->isDead())
            {
                it = gObjects.erase(it);
                continue;
            }
            json::object o;
            o["pixel_area"] = vobj->getPixelArea();
            const LLVector3d pos = vobj->getPositionGlobal();
            o["pos_global"] = vec3d(pos);
            o["in_agent_parcel"] = parcels ? parcels->inAgentParcel(pos) : false;
            o["selected"] = vobj->isSelected();
            // LLVOVolume::hasMediaPermission: LLSelectMgr::findObjectPermissions (only selected objects have them)
            const LLPermissions* perm = LLSelectMgr::instanceExists()
                ? LLSelectMgr::getInstance()->findObjectPermissions(vobj) : nullptr;
            o["group_if_selected"] = perm ? perm->getGroup().asString() : std::string();
            o["in_group_if_selected"] = perm ? gAgent.isInGroup(perm->getGroup()) : false;
            objects[vobj->getID().asString()] = std::move(o);
            ++it;
        }
        s["objects"] = std::move(objects);

        json::object settings;
        for (const std::string& name : gWatchedSettings)
        {
            LLControlVariable* control = gSavedSettings.getControl(name);
            settings[name] = control ? fromLLSD(control->getValue()) : json::value();
        }
        s["settings"] = std::move(settings);
        return json::serialize(s);
    }

    void publishSnapshot(bool force)
    {
        const auto now = std::chrono::steady_clock::now();
        if (!force && now - gLastBuild < std::chrono::milliseconds(50))
        {
            return;
        }
        gLastBuild = now;
        std::string body = buildSnapshot();
        if (body == gLastSnapshotBody)
        {
            return;
        }
        gLastSnapshotBody = body;
        ++gSnapshotSerial;
        Snapshot& slot = gSnapshot.back();
        slot.serial = gSnapshotSerial;
        slot.json = "{\"serial\":" + std::to_string(gSnapshotSerial) + "," + body.substr(1);
        gSnapshot.publish();
    }

    const json::value* field(const json::object& o, const char* name)
    {
        auto it = o.find(name);
        return it == o.end() ? nullptr : &it->value();
    }

    std::string getStr(const json::object& o, const char* name)
    {
        const json::value* v = field(o, name);
        return v && v->is_string() ? std::string(v->as_string().c_str()) : std::string();
    }

    void capPost(const json::object& o)
    {
        const std::string request_id = getStr(o, "request_id");
        const std::string url = getStr(o, "url");
        const json::value* body = field(o, "body");
        LLSD payload = body ? LlsdFromJson(*body) : LLSD();
        if (url.empty())
        {
            json::object ev;
            ev["ev"] = "http";
            ev["request_id"] = request_id;
            ev["ok"] = false;
            ev["status"] = 0;
            ev["message"] = "no url";
            push(ev);
            return;
        }
        cf::http::callbackHttpPost(url, payload,
            [request_id](const LLSD& result)
            {
                LLSD content = result;
                content.erase(LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS);
                json::object ev;
                ev["ev"] = "http";
                ev["request_id"] = request_id;
                ev["ok"] = true;
                ev["body"] = fromLLSD(content);
                push(ev);
            },
            [request_id](const LLSD& http_results)
            {
                json::object ev;
                ev["ev"] = "http";
                ev["request_id"] = request_id;
                ev["ok"] = false;
                ev["status"] = http_results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_STATUS].asInteger();
                ev["message"] = http_results[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_MESSAGE].asString();
                push(ev);
            });
    }

    // LLViewerMediaImpl::mimeDiscoveryCoro's request, verbatim except the headers start from cf::http::newHeaders()
    // (the library's User-Agent); the C# does the rest of the coroutine with the answer.
    void mimeProbeCoro(std::string request_id, std::string url)
    {
        LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
        LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
            httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("mimeDiscoveryCoro", httpPolicy);
        LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
        LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
        LLCore::HttpHeaders::ptr_t httpHeaders = cf::http::newHeaders();

        httpOpts->setFollowRedirects(true);
        httpOpts->setHeadersOnly(true);

        httpHeaders->append(HTTP_OUT_HEADER_ACCEPT, "*/*");
        httpHeaders->append(HTTP_OUT_HEADER_COOKIE, "");

        LLSD result = httpAdapter->getRawAndSuspend(httpRequest, url, httpOpts, httpHeaders);

        LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);
        if (!status)
        {
            LL_WARNS() << "Error retrieving media headers." << LL_ENDL;
        }

        LLSD resultHeaders = httpResults[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_HEADERS];
        const std::string& mediaType = resultHeaders[HTTP_IN_HEADER_CONTENT_TYPE].asStringRef();
        std::string::size_type idx1 = mediaType.find_first_of(";");
        std::string mimeType = mediaType.substr(0, idx1);

        json::object ev;
        ev["ev"] = "mime";
        ev["request_id"] = request_id;
        ev["ok"] = (bool)status;
        ev["mime_type"] = mimeType;     // empty: the C# treats it as text/html (Firestorm's rule)
        push(ev);
    }

    void runOp(const std::string& text)
    {
        boost::system::error_code ec;
        json::value root = json::parse(text, ec);
        if (ec || !root.is_object())
        {
            LL_WARNS("Media") << "media op is not a JSON object: " << text << LL_ENDL;
            return;
        }
        const json::object& o = root.as_object();
        const std::string name = getStr(o, "op");
        if (name == "watch_settings")
        {
            if (const json::value* names = field(o, "names"); names && names->is_array())
            {
                for (const json::value& n : names->as_array())
                {
                    if (n.is_string())
                    {
                        gWatchedSettings.insert(std::string(n.as_string().c_str()));
                    }
                }
            }
            publishSnapshot(true);
        }
        else if (name == "cap_post")
        {
            capPost(o);
        }
        else if (name == "media_impls")
        {
            // LLViewerMedia's priority list for the native mirrors (port/seams/llviewermedia.h)
            LLViewerMedia::getInstance()->applyImpls(LlsdFromJson(root));
        }
        else if (name == "media_faces")
        {
            mediaFaces(o);
        }
        else if (name == "focus_zoom")
        {
            // LLViewerMediaFocus::focusZoomOnMedia (the C# found the impl's object and face)
            LLUUID media_id(getStr(o, "media_id"));
            LLViewerObject* obj = gObjectList.findObject(LLUUID(getStr(o, "object")));
            const json::value* f = field(o, "face");
            LLViewerMediaFocus::getInstance()->focusZoomOnMedia(media_id, obj,
                f && f->is_number() ? (S32)f->to_number<double>() : 0);
        }
        else if (name == "zoom")
        {
            // the controls' zoom button (LLPanelPrimMediaControls::onClickZoom): next / reset / unzoom
            const std::string what = getStr(o, "what");
            LLViewerMediaFocus* focus = LLViewerMediaFocus::getInstance();
            if (what == "next") focus->nextZoomLevel();
            else if (what == "reset") focus->resetZoomLevel(true);
            else if (what == "unzoom") focus->unZoom();
        }
        else if (name == "set_focus_face")
        {
            // LLPanelPrimMediaControls::focusOnTarget: LLViewerMediaFocus::setFocusFace(objectp, mTargetObjectFace,
            // media_impl, mTargetObjectNormal) when the target impl has no focus (the C# checked)
            LLUUID media_id(getStr(o, "media_id"));
            LLViewerObject* obj = gObjectList.findObject(LLUUID(getStr(o, "object")));
            const json::value* f = field(o, "face");
            LLVector3 normal;
            if (const json::value* nv = field(o, "normal"); nv && nv->is_array() && nv->as_array().size() >= 3)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const json::value& c = nv->as_array()[i];
                    normal.mV[i] = c.is_number() ? (F32)c.to_number<double>() : 0.f;
                }
            }
            if (obj && cf::media_bridge::implExists(media_id))
            {
                LLViewerMediaFocus::getInstance()->setFocusFace(obj, f && f->is_number() ? (S32)f->to_number<double>() : 0,
                                                                media_id, normal);
            }
        }
        else if (name == "load_url")
        {
            // LLPanelPrimMediaControls::onClickOpen: LLWeb::loadURL(impl->getCurrentMediaURL()) (PreferredBrowserBehavior,
            // the library's open-URL event)
            const std::string url = getStr(o, "url");
            if (!url.empty())
            {
                LLWeb::loadURL(url);
            }
        }
        else if (name == "clear_focus")
        {
            LLViewerMediaFocus::getInstance()->clearFocus();
        }
        else if (name == "face_media")
        {
            faceMedia(o);
        }
        else if (name == "selection_set_media")
        {
            // LLFloaterMediaSettings::apply (C#): LLSelectMgr::selectionSetMedia
            LLSD in = LlsdFromJson(root);
            LLSelectMgr::getInstance()->selectionSetMedia((U8)in["flags"].asInteger(), in["data"]);
            // the C# runs LLFloaterMediaSettings::apply's postApply now, after the sync_media / send_media_update
            // events selectionSetMedia queued (Firestorm runs them in that order, synchronously)
            mediaSettingsFloater("applied");
        }
        else if (name == "mime_probe")
        {
            cf::launchCoro("mimeDiscoveryCoro",
                           boost::bind(&mimeProbeCoro, getStr(o, "request_id"), getStr(o, "url")));
        }
        else
        {
            LL_WARNS("Media") << "unknown media op " << name << LL_ENDL;
        }
    }
}

// ---- library thread ---------------------------------------------------------------------------------------------

void init()
{
}

void tick()
{
    std::vector<std::string> ops;
    gOps.drain([&ops](std::string& op) { ops.push_back(std::move(op)); });
    for (const std::string& op : ops)
    {
        runOp(op);
    }
    // LLViewerMedia::updateMedia -> LLViewerMediaFocus::update (the controls' face, focus lost, build mode)
    if (LLViewerMediaFocus::instanceExists() || !gFaceTable.empty())
    {
        LLViewerMediaFocus::getInstance()->update();
    }

    // Faces re-made since (a LOD or volume change) get their media back, as LLViewerMediaTexture::setPlaying's
    // findFaces does every time the impl updates
    for (const auto& entry : gFaceMedia)
    {
        LLVOVolume* vobj = dynamic_cast<LLVOVolume*>(gObjectList.findObject(entry.first.first));
        if (vobj && vobj->mDrawable.notNull())
        {
            LLFace* facep = entry.first.second < vobj->mDrawable->getNumFaces()
                ? vobj->mDrawable->getFace(entry.first.second) : nullptr;
            if (facep && (!facep->hasMedia() || !facep->getTexture() ||
                          facep->getTexture()->getID() != entry.second))
            {
                applyFaceMedia(vobj, entry.first.second, entry.second);
            }
        }
    }
    publishSnapshot(false);
}

const FaceMedia* faceMedia(const LLUUID& object_id, S32 face)
{
    auto obj = gFaceTable.find(object_id);
    if (obj == gFaceTable.end())
    {
        return nullptr;
    }
    auto row = obj->second.find(face);
    return row == obj->second.end() ? nullptr : &row->second;
}

bool implExists(const LLUUID& media_id)
{
    return media_id.notNull() && gImplRefs.count(media_id) != 0;
}

void inputEvent(const char* op, const LLUUID& media_id, const LLSD& extra)
{
    json::object ev;
    ev["ev"] = "input";
    ev["op"] = op;
    ev["media_id"] = media_id.notNull() ? media_id.asString() : std::string();
    if (extra.isMap())
    {
        json::value e = fromLLSD(extra);
        if (e.is_object())
        {
            for (auto& kv : e.as_object())
            {
                ev[kv.key()] = kv.value();
            }
        }
    }
    push(ev);
}

void selectionMedia(const LLSD& selection)
{
    json::value v = fromLLSD(selection);
    json::object ev = v.is_object() ? v.as_object() : json::object();
    ev["ev"] = "selection_media";
    push(ev);
}

void mediaSettingsFloater(const char* cmd)
{
    json::object ev;
    ev["ev"] = "media_settings";
    ev["cmd"] = cmd;
    push(ev);
}

void syncMediaData(LLVOVolume* vobj, S32 te, const LLSD& media_data, bool merge, bool ignore_agent)
{
    if (!vobj || vobj->isDead())
    {
        return;
    }
    onObjectUpdate(vobj, 0);    // the TE media flags selectionSetMedia just set
    json::object ev;
    ev["ev"] = "sync_media";
    ev["id"] = vobj->getID().asString();
    ev["te"] = te;
    ev["data"] = fromLLSD(media_data);
    ev["merge"] = merge;
    ev["ignore_agent"] = ignore_agent;
    push(ev);
}

void sendMediaDataUpdate(LLVOVolume* vobj)
{
    if (!vobj || vobj->isDead())
    {
        return;
    }
    json::object ev;
    ev["ev"] = "send_media_update";
    ev["id"] = vobj->getID().asString();
    push(ev);
}

bool isMediaTexture(const LLUUID& id)
{
    return id.notNull() && LLViewerMediaTexture::findMediaTexture(id) != nullptr;
}

void onObjectUpdate(LLVOVolume* vobj, U32 media_flags)
{
    if (!vobj || vobj->isDead())
    {
        return;
    }
    const bool tracked = gObjects.count(vobj->getID()) != 0;
    const bool has_media = hasAnyMedia(vobj);
    if (!has_media && !tracked)
    {
        return;     // never had media: nothing for the client
    }

    // llvovolume.cpp processUpdateMessage: "OpenSim returns a zero" (FS:CR), then
    // "If only the media URL changed, and it isn't a media version URL, ignore it"
    const char* request = "none";
    if (media_flags != 0 && (media_flags & (LLViewerObject::MEDIA_URL_REMOVED | LLViewerObject::MEDIA_URL_ADDED |
                                            LLViewerObject::MEDIA_URL_UPDATED | LLViewerObject::MEDIA_FLAGS_CHANGED)))
    {
        const std::string url = vobj->getMediaURL();
        if (!((media_flags & (LLViewerObject::MEDIA_URL_ADDED | LLViewerObject::MEDIA_URL_UPDATED)) &&
              !url.empty() && !LLTextureEntry::isMediaVersionString(url)))
        {
            request = (media_flags & LLViewerObject::MEDIA_FLAGS_CHANGED) ? "fetch_new" : "fetch";
        }
        else
        {
            LL_INFOS("MediaOnAPrim") << "Ignoring media update for: " << vobj->getID() << " Media URL: " << url << LL_ENDL;
        }
    }

    json::object ev;
    ev["ev"] = "object";
    ev["id"] = vobj->getID().asString();
    LLViewerRegion* region = vobj->getRegion();
    ev["region"] = region ? std::to_string(region->getHandle()) : std::string();
    const U8 count = vobj->getNumTEs();
    ev["te_count"] = count;
    json::array media;
    for (U8 i = 0; i < count; ++i)
    {
        const LLTextureEntry* te = vobj->getTE(i);
        media.push_back(te && te->hasMedia() ? 1 : 0);
    }
    ev["media"] = std::move(media);
    ev["url"] = vobj->getMediaURL();
    ev["request"] = request;
    ev["attachment"] = vobj->isAttachment();
    ev["hud"] = vobj->isHUDAttachment();
    LLVOAvatar* avatar = vobj->getAvatar();
    ev["on_other_avatar"] = vobj->isAttachment() && avatar && avatar != gAgentAvatarp;
    ev["owner_you"] = vobj->permYouOwner();
    push(ev);

    gObjects[vobj->getID()] = vobj;
}

void onObjectDead(LLVOVolume* vobj)
{
    if (!vobj)
    {
        return;
    }
    auto it = gObjects.find(vobj->getID());
    if (it == gObjects.end())
    {
        return;
    }
    gObjects.erase(it);
    auto table = gFaceTable.find(vobj->getID());
    if (table != gFaceTable.end())
    {
        dropRows(table);
    }
    for (auto f = gFaceMedia.begin(); f != gFaceMedia.end();)
    {
        f = f->first.first == vobj->getID() ? gFaceMedia.erase(f) : std::next(f);
    }
    json::object ev;
    ev["ev"] = "dead";
    ev["id"] = vobj->getID().asString();
    push(ev);
}

// ---- any thread -------------------------------------------------------------------------------------------------

int32_t poll(char* buffer, int32_t capacity)
{
    return gEvents.poll(buffer, capacity);
}

void op(const char* json)
{
    if (json)
    {
        gOps.push(std::string(json));
    }
}

int32_t readSnapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial)
{
    gSnapshot.acquire();
    const Snapshot* current = gSnapshot.current();
    if (current->serial == 0 || current->serial == have_serial)
    {
        return 0;
    }
    const int32_t size = (int32_t)current->json.size();
    if (!buffer || capacity < size)
    {
        return -size;
    }
    std::memcpy(buffer, current->json.data(), size);
    if (serial)
    {
        *serial = current->serial;
    }
    return size;
}

}
}
