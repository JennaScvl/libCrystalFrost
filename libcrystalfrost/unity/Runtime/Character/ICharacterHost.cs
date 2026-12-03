// Part of libcrystalfrost (LGPL 2.1). Everything the character/motion port reads from outside its own classes, and every

namespace CrystalFrost.Runtime.Character
{
    public interface ICharacterHost
    {

        LLUUID getID();


        double getFrameTimeSeconds();

        int getFrameCount();

        LLSmoothInterpolation getSmoothInterpolation();


        LLVector3 getCharacterPosition();

        LLQuaternion getCharacterRotation();

        LLVector3 getCharacterVelocity();

        LLVector3 getCharacterAngularVelocity();

        void getGround(LLVector3 inPos, out LLVector3 outPos, out LLVector3 outNorm);

        float getTimeDilation();

        float getPixelArea();

        LLVector3d getPosGlobalFromAgent(LLVector3 position);

        LLVector3 getPosAgentFromGlobal(LLVector3d position);

        float getPreferredPelvisHeight();


        void requestStopMotion(LLMotion motion);

        LLUUID remapMotionID(LLUUID id);


        void requestAnimationAsset(LLUUID asset_id);


        bool setVisualParamWeight(string param_name, float weight, bool upload_bake);

        bool setVisualParamWeight(int index, float weight, bool upload_bake);

        float getVisualParamWeight(string param_name);

        float getVisualParamWeight(int index);

        void updateVisualParams();


        ILLVisualParamInfo getVisualParam(string param_name);

        bool hasUpperBodyMesh();

        bool isSelf();

        bool getAvatarPhysics();

        float getPhysicsLODFactor();
    }
}
