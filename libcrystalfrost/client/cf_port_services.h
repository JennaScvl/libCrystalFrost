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
        void init(textures::Fetcher* fetcher);

        void useUiTexture(const LLUUID& id, bool use);

        void reset();

        void shutdown();
    }
}
