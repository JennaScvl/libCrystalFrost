// Part of libcrystalfrost (LGPL 2.1). The read-only view of an avatar visual parameter (indra/llcharacter/llvisualparam.h
// LLVisualParam / LLVisualParamInfo, indra/newview/llviewervisualparam.h LLViewerVisualParam, indra/llappearance/
// lldriverparam.h LLDriverParam) that LLEmote and LLPhysicsMotion read through ICharacterHost.getVisualParam.

namespace CrystalFrost.Runtime.Character
{
    /// <summary>llvisualparam.h EVisualParamGroup.</summary>
    public enum EVisualParamGroup
    {
        VISUAL_PARAM_GROUP_TWEAKABLE,
        VISUAL_PARAM_GROUP_ANIMATABLE,
        VISUAL_PARAM_GROUP_TWEAKABLE_NO_TRANSMIT,
        VISUAL_PARAM_GROUP_TRANSMIT_NOT_TWEAKABLE, // deprecated params that used to be tweakable.
        NUM_VISUAL_PARAM_GROUPS
    }

    /// <summary>
    /// The parts of an LLVisualParam the motions read. CF-DEVIATION: Firestorm hands out the LLVisualParam object
    /// and the motions call setWeight / getWeight on it; here the description is read-only and the weight goes
    /// through the host by id (ICharacterHost.get/setVisualParamWeight(getID(), ...)), which is exactly what
    /// LLCharacter::setVisualParamWeight(const LLVisualParam*, ...) does in Firestorm.
    ///
    /// What the host's setVisualParamWeight(id, weight, upload_bake) must do (LLVisualParam::setWeight and its
    /// overrides), so the motions' results match Firestorm's:
    /// <list type="bullet">
    /// <item>clamp the weight to [getMinWeight(), getMaxWeight()] unless the param is animating (overshoot allowed),
    /// then pass the same weight to the next param of the same id (mNext), if any;</item>
    /// <item>for a driver param (getDrivenParamsCount() &gt; 0): LLDriverParam::setWeight, i.e. also set every driven
    /// param from the driver's weight through each LLDrivenEntry's min1/max1/max2/min2 ramp. LLPhysicsMotion writes
    /// a hidden driver to 0 first and then each driven param directly, the same order as Firestorm, so the driven
    /// params end at the values LLPhysicsMotion computed;</item>
    /// <item>morphs and skeletal distortions only change on updateVisualParams().</item>
    /// </list>
    /// </summary>
    public interface ILLVisualParamInfo
    {
        /// <summary>LLVisualParam::getID().</summary>
        int getID();

        /// <summary>LLVisualParam::getName().</summary>
        string getName();

        /// <summary>LLVisualParam::getMinWeight() (mInfo-&gt;mMinWeight).</summary>
        float getMinWeight();

        /// <summary>LLVisualParam::getMaxWeight() (mInfo-&gt;mMaxWeight).</summary>
        float getMaxWeight();

        /// <summary>LLVisualParam::getDefaultWeight() (mInfo-&gt;mDefaultWeight).</summary>
        float getDefaultWeight();

        /// <summary>LLVisualParam::getGroup().</summary>
        EVisualParamGroup getGroup();

        /// <summary>LLDriverParam::getDrivenParamsCount(); 0 for a param that is not a driver.</summary>
        int getDrivenParamsCount();

        /// <summary>LLDriverParam::getDrivenParam(index): the driven param's description, null out of range.</summary>
        ILLVisualParamInfo getDrivenParam(int index);
    }
}
