// Part of libcrystalfrost (LGPL 2.1). The read-only view of an avatar visual parameter (indra/llcharacter/llvisualparam.h

namespace CrystalFrost.Runtime.Character
{
    public enum EVisualParamGroup
    {
        VISUAL_PARAM_GROUP_TWEAKABLE,
        VISUAL_PARAM_GROUP_ANIMATABLE,
        VISUAL_PARAM_GROUP_TWEAKABLE_NO_TRANSMIT,
        VISUAL_PARAM_GROUP_TRANSMIT_NOT_TWEAKABLE, // deprecated params that used to be tweakable.
        NUM_VISUAL_PARAM_GROUPS
    }

    public interface ILLVisualParamInfo
    {
        int getID();

        string getName();

        float getMinWeight();

        float getMaxWeight();

        float getDefaultWeight();

        EVisualParamGroup getGroup();

        int getDrivenParamsCount();

        ILLVisualParamInfo getDrivenParam(int index);
    }
}
