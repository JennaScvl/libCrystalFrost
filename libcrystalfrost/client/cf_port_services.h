/*
 * libcrystalfrost - the services the ported Firestorm object layer asks for,
 * routed onto libcrystalfrost's own subsystems:
 *   - cf::TextureSource (stand-in images) -> cf::textures::Fetcher
 *   - the texture fetch priority          -> LLViewerFetchedTexture boost level / virtual size
 *   - LLVolumeImplFlexible::updateClass() -> no-op (the renderer simulates flexi prims)
 *
 * Network thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

class LLUUID;

namespace cf
{
    namespace textures
    {
        class Fetcher;
    }

    namespace port_services
    {
        // Once at startup (both must outlive the services).
        void init(textures::Fetcher* fetcher);

        // A UI image by texture id (profile pictures, pick and classified snapshots): the renderer's windows ask for
        // its pixels ({"op":"ui_texture","id","use":true}, client/cf_ui_bridge.cpp) and give it back ("use":false).
        // The texture is reference counted with the world's (Fetcher::acquire / release) and reaches the renderer as
        // CF_EVENT_TEXTURE keyed by the id, like a world texture; CF_EVENT_TEXTURE_RELEASED when the last user lets go.
        // A map tile's id (the world map, port/cf_world_map_model.h) is fetched from the tile's URL, never cached.
        void useUiTexture(const LLUUID& id, bool use);

        // Logout: drop in-flight image requests.
        void reset();

        // DLL teardown.
        void shutdown();
    }
}
