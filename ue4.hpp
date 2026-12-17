#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ue4 {

struct FVector {
    float X = 0.0f;
    float Y = 0.0f;
    float Z = 0.0f;

    float DistanceMeters(const FVector& other) const;
};

struct FRotator {
    float Pitch = 0.0f;
    float Yaw = 0.0f;
    float Roll = 0.0f;
};

struct FVector2D {
    float X = 0.0f;
    float Y = 0.0f;
};

struct FMinimalViewInfo {
    FVector Location;
    FRotator Rotation;
    float FOV = 90.0f;
};

struct FName {
    int32_t ComparisonIndex = 0;
    int32_t Number = 0;
};

template <typename T>
struct TArray {
    T* Data = nullptr;
    int32_t Count = 0;
    int32_t Max = 0;
};

struct UClass;

struct UObject {
    void** VTable;
    int32_t ObjectFlags;
    int32_t InternalIndex;
    UClass* ClassPrivate;
    FName NamePrivate;
    UObject* OuterPrivate;

    std::string GetName() const;
    std::string GetClassNameStr() const;
    bool IsA(const UClass* baseClass) const;
};

struct UField : UObject {
    UField* Next;
};

struct FField {
    void** VTable;
    void* ClassPrivate;
    void* OwnerContainer;
    void* OwnerFlag;
    FField* Next;
    FName NamePrivate;
    uint32_t FlagsPrivate;
};

struct FProperty : FField {
    int32_t ArrayDim;
    int32_t ElementSize;
    uint64_t PropertyFlags;
    uint16_t RepIndex;
    uint8_t BlueprintReplicationCondition;
    uint8_t Pad;
    int32_t Offset_Internal;
};

struct UStruct : UField {
    void* StructBaseChainArray;
    int32_t NumStructBasesInChainMinusOne;
    uint32_t PadChain;
    UStruct* SuperStruct;
    UField* Children;
    FField* ChildProperties;
};

struct UClass : UStruct {};

struct Offsets {
    int32_t World_PersistentLevel = 0x30;
    int32_t World_OwningGameInstance = 0x180;
    int32_t Level_Actors = 0x98;
    int32_t GameInstance_LocalPlayers = 0x38;
    int32_t Player_PlayerController = 0x30;
    int32_t PC_AcknowledgedPawn = 0x2A0;
    int32_t PC_PlayerCameraManager = 0x2B8;
    int32_t PCM_CameraCachePrivate = 0x1AE0;
    int32_t CameraCache_POV = 0x10;
    int32_t Actor_RootComponent = 0x130;
    int32_t SceneComp_RelativeLocation = 0x11C;
};

bool Initialize();
void Shutdown();
const Offsets& GetOffsets();

UObject* GetWorld();
std::string GetNameByIndex(int32_t comparisonIndex);
int32_t FindPropertyOffset(const UStruct* structObj, const char* propName);

bool GetCameraPOV(FMinimalViewInfo& outPOV);
bool GetActorLocation(const UObject* actor, FVector& outLoc);
bool GetPlayerSpawnTarget(float forwardDist, FVector& outTargetLoc);
bool SetActorLocation(UObject* actor, const FVector& newLoc);
bool WorldToScreen(const FVector& worldLoc, const FMinimalViewInfo& pov, float screenW, float screenH, FVector2D& outScreen);

UObject* FindObjectByName(const char* partialName);
UObject* GetActorMesh(const UObject* actor);
bool GetActorHealth(const UObject* actor, float& outHp, float& outMaxHp);
std::string GetActorWeaponName(const UObject* actor);
bool GetMeshSkeletonSegments(UObject* mesh, std::vector<std::pair<FVector, FVector>>& outSegments);
bool GetActorBonePosition(const UObject* actor, bool head, FVector& outPos);
void ApplyMeshChams(UObject* mesh, bool customDepth, int32_t stencilVal);
void UpdateAirbrake(bool enabled, float speed, float deltaSeconds);
void UpdateFOV(bool enabled, float fov);
void UpdateThirdPerson(bool enabled);
void UpdateFreecam(bool enabled, float speed, float deltaSeconds, bool teleportOnExit);
void UpdateDisableSecurity(bool enabled);
void UpdateGodmodeAndHeal(bool godmode, bool& pendingHeal);

bool GetControlRotation(FRotator& outRot);
void SetControlRotation(const FRotator& rot);
void ApplyPointWallDamage(UObject* targetActor, float damage);
bool IsTargetVisible(const FVector& start, const FVector& end, const UObject* targetActor);
void UpdateAntiAim(int mode, float spinSpeed, float manualYaw, float deltaSeconds);
void UpdateWeaponChams(bool enabled, bool rgb, float timeSec);
void UpdateSkyboxColor(bool enabled, bool rgb, float r, float g, float b, float timeSec);
void UpdateBunnyHop(bool enabled, float speed);

struct WeaponModSettings {
    bool infiniteAmmo = false;
    bool noRecoil = false;
    bool noSpread = false;
    bool fullAuto = false;
    bool rapidFire = false;
    float fireDelay = 0.04f;
    bool customDamage = false;
    float damageValue = 500.0f;
};

void UpdateWeaponMods(const WeaponModSettings& settings);
std::string GetHeldWeaponsSummary();
std::vector<std::string> GetLoadedWeaponMeshes();
bool ApplyWeaponModel(const std::string& meshName);

struct GameThreadActions {
    bool freecam = false;
    bool freecamTeleportOnExit = true;
    float freecamSpeed = 1500.0f;
    bool airbrake = false;
    float airbrakeSpeed = 1200.0f;
    bool fovChanger = false;
    float customFov = 110.0f;
    bool thirdPerson = false;
    bool disableSecurity = false;
    bool godmode = false;
    bool pendingHeal = false;
    WeaponModSettings weaponMods{};

    bool pendingApplyWeaponModel = false;
    std::string pendingWeaponMeshName;
    bool lastWeaponModelResult = false;
};

GameThreadActions& GetGameThreadActions();
void InstallGameThreadHook();

}
