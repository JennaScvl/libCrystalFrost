// Part of libcrystalfrost (LGPL 2.1). lloutfitobserver.cpp, ported to C#: watches the COF and the base outfit,
// keeps LLAppearanceMgr's dirty state and signals the panels.
//
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.

using System;
using CrystalFrost.Runtime.Inventory;

namespace CrystalFrost.Runtime.Outfits
{
    public sealed class LLOutfitObserver : LLInventoryObserver
    {
        private static readonly LLOutfitObserver sInstance = new LLOutfitObserver();
        public static LLOutfitObserver instance() => sInstance;

        private int mCOFLastVersion = LLViewerInventoryCategory.VERSION_UNKNOWN;
        private LLUUID mBaseOutfitId;
        private int mBaseOutfitLastVersion = LLViewerInventoryCategory.VERSION_UNKNOWN;
        private LLUUID mItemNameHash;
        private bool mLastOutfitDirtiness;
        private bool mRegistered;

        public event Action BOFReplaced;
        public event Action BOFChanged;
        public event Action COFChanged;
        public event Action COFSaved;
        public event Action OutfitLockChanged;

        internal void ensureRegistered()
        {
            if (mRegistered) return;
            mRegistered = true;
            LLInventoryModel.gInventory.addObserver(this);
        }

        internal void reset()
        {
            mCOFLastVersion = LLViewerInventoryCategory.VERSION_UNKNOWN;
            mBaseOutfitId = LLUUID.Null;
            mBaseOutfitLastVersion = LLViewerInventoryCategory.VERSION_UNKNOWN;
            mItemNameHash = LLUUID.Null;
            mLastOutfitDirtiness = false;
        }

        public override void changed(uint mask)
        {
            if (!LLInventoryModel.gInventory.isInventoryUsable()) return;

            checkBaseOutfit();

            bool panel_updated = checkCOF();
            if (!panel_updated)
            {
                checkBaseOutfit();
            }
        }

        private static int getCategoryVersion(LLUUID cat_id)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(cat_id);
            return cat?.getVersion() ?? LLViewerInventoryCategory.VERSION_UNKNOWN;
        }

        private static string getCategoryName(LLUUID cat_id)
        {
            LLViewerInventoryCategory cat = LLInventoryModel.gInventory.getCategory(cat_id);
            return cat?.getName() ?? string.Empty;
        }

        private bool checkCOF()
        {
            LLUUID cof = LLAppearanceMgr.instance().getCOF();
            if (cof.isNull()) return false;

            bool cof_changed = false;
            LLUUID item_name_hash = LLInventoryModel.gInventory.hashDirectDescendentNames(cof);
            if (item_name_hash != mItemNameHash)
            {
                cof_changed = true;
                mItemNameHash = item_name_hash;
            }

            int cof_version = getCategoryVersion(cof);
            if (cof_version != mCOFLastVersion)
            {
                cof_changed = true;
                mCOFLastVersion = cof_version;
            }

            if (!cof_changed) return false;

            // dirtiness state should be updated before sending signal
            LLAppearanceMgr.instance().updateIsDirty();
            COFChanged?.Invoke();

            if (mLastOutfitDirtiness != LLAppearanceMgr.instance().isOutfitDirty())
            {
                if (!LLAppearanceMgr.instance().isOutfitDirty())
                {
                    COFSaved?.Invoke();
                }
                mLastOutfitDirtiness = LLAppearanceMgr.instance().isOutfitDirty();
            }
            return true;
        }

        private void checkBaseOutfit()
        {
            LLUUID baseoutfit_id = LLAppearanceMgr.instance().getBaseOutfitUUID();

            if (baseoutfit_id == mBaseOutfitId)
            {
                if (baseoutfit_id.isNull()) return;

                int baseoutfit_ver = getCategoryVersion(baseoutfit_id);
                if (baseoutfit_ver == mBaseOutfitLastVersion) return;
            }
            else
            {
                mBaseOutfitId = baseoutfit_id;
                BOFReplaced?.Invoke();

                if (baseoutfit_id.isNull()) return;

                mBaseOutfitLastVersion = getCategoryVersion(mBaseOutfitId);
            }

            LLAppearanceMgr app_mgr = LLAppearanceMgr.instance();
            // dirtiness state should be updated before sending signal
            app_mgr.updateIsDirty();
            BOFChanged?.Invoke();

            if (mLastOutfitDirtiness != app_mgr.isOutfitDirty())
            {
                if (!app_mgr.isOutfitDirty())
                {
                    COFSaved?.Invoke();
                }
                mLastOutfitDirtiness = app_mgr.isOutfitDirty();
            }
        }

        public void notifyOutfitLockChanged() => OutfitLockChanged?.Invoke();

        public LLUUID getBaseOutfitId() => mBaseOutfitId;
        public string getBaseOutfitName() => getCategoryName(mBaseOutfitId);
    }
}
