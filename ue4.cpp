#include "ue4.hpp"
#include "memory.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ue4 {

static uintptr_t g_GWorld = 0;
static uintptr_t g_FNamePool = 0;
static uintptr_t g_GObjects = 0;
static Offsets g_Offsets{};
static GameThreadActions g_Actions{};

using ProcessEventFn = void(__fastcall*)(UObject*, UObject*, void*);
static void** g_ViewportVTable = nullptr;
static ProcessEventFn g_OrigViewportPE = nullptr;
static DWORD g_GameThreadId = 0;

float FVector::DistanceMeters(const FVector& other) const {
    float dx = X - other.X;
    float dy = Y - other.Y;
    float dz = Z - other.Z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0f;
}

std::string GetNameByIndex(int32_t comparisonIndex) {
    if (!g_FNamePool || comparisonIndex <= 0) return "";

    const uint32_t blockIdx = static_cast<uint32_t>(comparisonIndex) >> 16;
    const uint32_t offset = static_cast<uint32_t>(comparisonIndex) & 0xFFFF;
    if (blockIdx >= 8192) return "";

    auto blocks = reinterpret_cast<uint8_t**>(g_FNamePool + 0x10);
    uint8_t* block = blocks[blockIdx];
    if (!mem::IsValidPtr(block)) return "";

    uint8_t* entry = block + offset * 2;
    uint16_t header = *reinterpret_cast<uint16_t*>(entry);
    bool isWide = (header & 1) != 0;
    uint16_t len = header >> 6;
    if (len == 0 || len > 512) return "";

    if (!isWide) {
        return std::string(reinterpret_cast<const char*>(entry + 2), len);
    }

    auto wptr = reinterpret_cast<const wchar_t*>(entry + 2);
    std::string out;
    out.reserve(len);
    for (uint16_t i = 0; i < len; ++i) {
        wchar_t wc = wptr[i];
        out.push_back(wc < 128 ? static_cast<char>(wc) : '?');
    }
    return out;
}

std::string UObject::GetName() const {
    if (!mem::IsValidPtr(this)) return "";
    return GetNameByIndex(NamePrivate.ComparisonIndex);
}

std::string UObject::GetClassNameStr() const {
    if (!mem::IsValidPtr(this) || !mem::IsValidPtr(ClassPrivate)) return "";
    return ClassPrivate->GetName();
}

bool UObject::IsA(const UClass* baseClass) const {
    if (!mem::IsValidPtr(this) || !mem::IsValidPtr(baseClass)) return false;
    for (const UStruct* cur = ClassPrivate; mem::IsValidPtr(cur); cur = cur->SuperStruct) {
        if (cur == baseClass) return true;
    }
    return false;
}

int32_t FindPropertyOffset(const UStruct* structObj, const char* propName) {
    if (!mem::IsValidPtr(structObj) || !propName) return -1;

    for (const UStruct* s = structObj; mem::IsValidPtr(s); s = s->SuperStruct) {
        for (FField* field = s->ChildProperties; mem::IsValidPtr(field); field = field->Next) {
            std::string name = GetNameByIndex(field->NamePrivate.ComparisonIndex);
            if (name == propName) {
                auto prop = reinterpret_cast<FProperty*>(field);
                return prop->Offset_Internal;
            }
        }
    }
    return -1;
}

static void ResolveDynamicOffsets() {
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;

    auto worldClass = world->ClassPrivate;
    if (int32_t off = FindPropertyOffset(worldClass, "PersistentLevel"); off > 0)
        g_Offsets.World_PersistentLevel = off;
    if (int32_t off = FindPropertyOffset(worldClass, "OwningGameInstance"); off > 0)
        g_Offsets.World_OwningGameInstance = off;

    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;

    if (int32_t off = FindPropertyOffset(gi->ClassPrivate, "LocalPlayers"); off > 0)
        g_Offsets.GameInstance_LocalPlayers = off;

    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;

    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;

    if (int32_t off = FindPropertyOffset(lp->ClassPrivate, "PlayerController"); off > 0)
        g_Offsets.Player_PlayerController = off;

    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;

    if (int32_t off = FindPropertyOffset(pc->ClassPrivate, "AcknowledgedPawn"); off > 0)
        g_Offsets.PC_AcknowledgedPawn = off;
    if (int32_t off = FindPropertyOffset(pc->ClassPrivate, "PlayerCameraManager"); off > 0)
        g_Offsets.PC_PlayerCameraManager = off;

    UObject* pcm = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_PlayerCameraManager);
    if (mem::IsValidPtr(pcm)) {
        if (int32_t off = FindPropertyOffset(pcm->ClassPrivate, "CameraCachePrivate"); off > 0)
            g_Offsets.PCM_CameraCachePrivate = off;
    }

    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (mem::IsValidPtr(pawn)) {
        if (int32_t off = FindPropertyOffset(pawn->ClassPrivate, "RootComponent"); off > 0)
            g_Offsets.Actor_RootComponent = off;
        UObject* root = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + g_Offsets.Actor_RootComponent);
        if (mem::IsValidPtr(root)) {
            if (int32_t off = FindPropertyOffset(root->ClassPrivate, "RelativeLocation"); off > 0)
                g_Offsets.SceneComp_RelativeLocation = off;
        }
    }
}

bool Initialize() {
    HMODULE mainMod = GetModuleHandleW(nullptr);
    if (!mainMod) return false;

    uintptr_t gwInstr = mem::FindPattern(mainMod, "48 8B 1D ? ? ? ? 48 85 DB 74 ? 41 B0 01");
    if (!gwInstr) return false;
    g_GWorld = mem::ResolveRip(gwInstr, 3, 7);

    uintptr_t fnInstr = mem::FindPattern(mainMod, "48 8D 0D ? ? ? ? E8 ? ? ? ? C6 05 ? ? ? ? 01 0F 10 03");
    if (!fnInstr) return false;
    g_FNamePool = mem::ResolveRip(fnInstr, 3, 7);

    uintptr_t goInstr = mem::FindPattern(mainMod, "48 8B 05 ? ? ? ? 48 8B 0C C8 48 8D 04 D1");
    if (goInstr) {
        g_GObjects = mem::ResolveRip(goInstr, 3, 7);
    }

    ResolveDynamicOffsets();
    return g_GWorld != 0 && g_FNamePool != 0;
}

const Offsets& GetOffsets() {
    return g_Offsets;
}

UObject* GetWorld() {
    if (!g_GWorld) return nullptr;
    return *reinterpret_cast<UObject**>(g_GWorld);
}

bool GetCameraPOV(FMinimalViewInfo& outPOV) {
    static bool resolvedOnce = false;
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return false;

    if (!resolvedOnce) {
        ResolveDynamicOffsets();
        resolvedOnce = true;
    }

    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return false;

    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return false;

    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return false;

    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return false;

    UObject* pcm = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_PlayerCameraManager);
    if (!mem::IsValidPtr(pcm)) return false;

    if (g_Offsets.PCM_CameraCachePrivate == 0x1AE0) {
        int32_t off = FindPropertyOffset(pcm->ClassPrivate, "CameraCachePrivate");
        if (off > 0) g_Offsets.PCM_CameraCachePrivate = off;
    }

    uintptr_t povAddr = reinterpret_cast<uintptr_t>(pcm) + g_Offsets.PCM_CameraCachePrivate + g_Offsets.CameraCache_POV;
    outPOV = mem::Read<FMinimalViewInfo>(povAddr);
    return outPOV.FOV > 1.0f && outPOV.FOV < 179.0f;
}

bool GetActorLocation(const UObject* actor, FVector& outLoc) {
    if (!mem::IsValidPtr(actor)) return false;
    UObject* root = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(actor) + g_Offsets.Actor_RootComponent);
    if (!mem::IsValidPtr(root)) return false;

    outLoc = mem::Read<FVector>(reinterpret_cast<uintptr_t>(root) + g_Offsets.SceneComp_RelativeLocation);
    return true;
}

static UObject* FindFunctionInClass(const UStruct* cls, const char* funcName) {
    if (!mem::IsValidPtr(cls) || !funcName) return nullptr;
    for (const UStruct* s = cls; mem::IsValidPtr(s); s = s->SuperStruct) {
        for (UField* f = s->Children; mem::IsValidPtr(f); f = f->Next) {
            if (f->GetName() == funcName) {
                return f;
            }
        }
    }
    return nullptr;
}

bool GetPlayerSpawnTarget(float forwardDist, FVector& outTargetLoc) {
    FMinimalViewInfo pov{};
    if (!GetCameraPOV(pov)) return false;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return false;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return false;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return false;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return false;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return false;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);

    FVector baseLoc = pov.Location;
    if (mem::IsValidPtr(pawn)) {
        FVector pawnLoc{};
        if (GetActorLocation(pawn, pawnLoc)) {
            baseLoc = pawnLoc;
        }
    }

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float yawRad = pov.Rotation.Yaw * kDegToRad;
    float fx = std::cos(yawRad);
    float fy = std::sin(yawRad);

    outTargetLoc.X = baseLoc.X + fx * forwardDist;
    outTargetLoc.Y = baseLoc.Y + fy * forwardDist;
    outTargetLoc.Z = baseLoc.Z + 25.0f;
    return true;
}

bool SetActorLocation(UObject* actor, const FVector& newLoc) {
    if (!mem::IsValidPtr(actor) || !mem::IsValidPtr(actor->VTable)) return false;

    static UObject* k2TeleportFn = nullptr;
    if (!mem::IsValidPtr(k2TeleportFn)) {
        k2TeleportFn = FindFunctionInClass(actor->ClassPrivate, "K2_TeleportTo");
    }

    if (mem::IsValidPtr(k2TeleportFn)) {
        struct {
            FVector DestLocation;
            FRotator DestRotation;
            bool ReturnValue;
        } params{newLoc, {0.0f, 0.0f, 0.0f}, false};

        using ProcessEventFn = void(__fastcall*)(UObject*, UObject*, void*);
        auto processEvent = reinterpret_cast<ProcessEventFn>(actor->VTable[0x44]);
        if (mem::IsValidPtr(reinterpret_cast<void*>(processEvent))) {
            processEvent(actor, k2TeleportFn, &params);
            return true;
        }
    }

    UObject* root = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(actor) + g_Offsets.Actor_RootComponent);
    if (!mem::IsValidPtr(root)) return false;
    *reinterpret_cast<FVector*>(reinterpret_cast<uintptr_t>(root) + g_Offsets.SceneComp_RelativeLocation) = newLoc;
    return true;
}

bool WorldToScreen(const FVector& worldLoc, const FMinimalViewInfo& pov, float screenW, float screenH, FVector2D& outScreen) {
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float radPitch = pov.Rotation.Pitch * kDegToRad;
    float radYaw = pov.Rotation.Yaw * kDegToRad;
    float radRoll = pov.Rotation.Roll * kDegToRad;

    float sp = std::sin(radPitch), cp = std::cos(radPitch);
    float sy = std::sin(radYaw), cy = std::cos(radYaw);
    float sr = std::sin(radRoll), cr = std::cos(radRoll);

    // UE4 FRotationMatrix axes
    FVector axisX{cp * cy, cp * sy, sp};
    FVector axisY{sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp};
    FVector axisZ{-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp};

    FVector delta{
        worldLoc.X - pov.Location.X,
        worldLoc.Y - pov.Location.Y,
        worldLoc.Z - pov.Location.Z
    };

    float tx = delta.X * axisY.X + delta.Y * axisY.Y + delta.Z * axisY.Z;
    float ty = delta.X * axisZ.X + delta.Y * axisZ.Y + delta.Z * axisZ.Z;
    float tz = delta.X * axisX.X + delta.Y * axisX.Y + delta.Z * axisX.Z;

    if (tz < 1.0f) return false;

    float fovRad = pov.FOV * kDegToRad;
    float tanHalfFov = std::tan(fovRad * 0.5f);
    float centerX = screenW * 0.5f;
    float centerY = screenH * 0.5f;

    outScreen.X = centerX + tx * (centerX / tanHalfFov) / tz;
    outScreen.Y = centerY - ty * (centerX / tanHalfFov) / tz;
    return true;
}

static std::string ToLowerStr(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static void CallProcessEvent(UObject* obj, UObject* func, void* params) {
    if (!mem::IsValidPtr(obj) || !mem::IsValidPtr(obj->VTable) || !mem::IsValidPtr(func)) return;
    using ProcessEventFn = void(__fastcall*)(UObject*, UObject*, void*);
    auto fn = reinterpret_cast<ProcessEventFn>(obj->VTable[0x44]);
    if (mem::IsValidPtr(reinterpret_cast<void*>(fn))) {
        fn(obj, func, params);
    }
}

UObject* FindObjectByName(const char* partialName) {
    if (!g_GObjects || !partialName) return nullptr;

    struct FUObjectItem {
        UObject* Object;
        int32_t Flags;
        int32_t ClusterRootIndex;
        int32_t SerialNumber;
    };

    auto chunks = *reinterpret_cast<FUObjectItem***>(g_GObjects);
    int32_t numElements = *reinterpret_cast<int32_t*>(g_GObjects + 0x14);
    if (!mem::IsValidPtr(chunks) || numElements <= 0 || numElements > 2000000) return nullptr;

    std::string target = ToLowerStr(partialName);
    for (int32_t i = 0; i < numElements; ++i) {
        int32_t chunkIdx = i / 65536;
        int32_t itemIdx = i % 65536;
        FUObjectItem* chunk = chunks[chunkIdx];
        if (!mem::IsValidPtr(chunk)) continue;

        UObject* obj = chunk[itemIdx].Object;
        if (!mem::IsValidPtr(obj)) continue;

        std::string name = ToLowerStr(obj->GetName());
        if (name == target || name.find(target) != std::string::npos) {
            return obj;
        }
    }
    return nullptr;
}

UObject* GetActorMesh(const UObject* actor) {
    if (!mem::IsValidPtr(actor) || !mem::IsValidPtr(actor->ClassPrivate)) return nullptr;

    static std::unordered_map<const UClass*, int32_t> meshOffsetCache;
    auto it = meshOffsetCache.find(actor->ClassPrivate);
    int32_t off = -1;
    if (it != meshOffsetCache.end()) {
        off = it->second;
    } else {
        off = FindPropertyOffset(actor->ClassPrivate, "Mesh");
        meshOffsetCache[actor->ClassPrivate] = off;
    }

    if (off <= 0) return nullptr;
    UObject* mesh = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(actor) + off);
    return mem::IsValidPtr(mesh) ? mesh : nullptr;
}

struct CharPropOffsets {
    int32_t hpOff = -1;
    bool hpIsInt = false;
    int32_t maxHpOff = -1;
    bool maxHpIsInt = false;
    int32_t weaponOff = -1;
};

static const CharPropOffsets& GetCharPropOffsets(const UClass* cls) {
    static std::unordered_map<const UClass*, CharPropOffsets> cache;
    auto it = cache.find(cls);
    if (it != cache.end()) return it->second;

    CharPropOffsets info{};
    for (const UStruct* s = cls; mem::IsValidPtr(s); s = s->SuperStruct) {
        for (FField* field = s->ChildProperties; mem::IsValidPtr(field); field = field->Next) {
            std::string fName = ToLowerStr(GetNameByIndex(field->NamePrivate.ComparisonIndex));
            if (fName.empty()) continue;

            std::string fClassName;
            if (mem::IsValidPtr(field->ClassPrivate)) {
                // FFieldClass::Name is FName at +0x00
                fClassName = ToLowerStr(GetNameByIndex(*reinterpret_cast<const int32_t*>(field->ClassPrivate)));
            }

            auto prop = reinterpret_cast<const FProperty*>(field);
            bool isFloat = (fClassName.find("float") != std::string::npos);
            bool isInt = (fClassName.find("int") != std::string::npos);
            bool isObj = (fClassName.find("object") != std::string::npos);

            if ((isFloat || isInt) && (fName == "health" || fName == "hp" || fName == "currenthealth" || fName == "currenthp")) {
                if (info.hpOff < 0) {
                    info.hpOff = prop->Offset_Internal;
                    info.hpIsInt = isInt;
                }
            } else if ((isFloat || isInt) && (fName == "maxhealth" || fName == "maxhp")) {
                if (info.maxHpOff < 0) {
                    info.maxHpOff = prop->Offset_Internal;
                    info.maxHpIsInt = isInt;
                }
            } else if (isObj && info.weaponOff < 0 &&
                       (fName.find("weapon") != std::string::npos ||
                        fName.find("gun") != std::string::npos ||
                        fName.find("equipped") != std::string::npos)) {
                info.weaponOff = prop->Offset_Internal;
            }
        }
    }

    cache[cls] = info;
    return cache[cls];
}

bool GetActorHealth(const UObject* actor, float& outHp, float& outMaxHp) {
    if (!mem::IsValidPtr(actor) || !mem::IsValidPtr(actor->ClassPrivate)) return false;
    const auto& info = GetCharPropOffsets(actor->ClassPrivate);
    if (info.hpOff < 0) return false;

    uintptr_t base = reinterpret_cast<uintptr_t>(actor);
    outHp = info.hpIsInt ? static_cast<float>(mem::Read<int32_t>(base + info.hpOff))
                         : mem::Read<float>(base + info.hpOff);

    if (info.maxHpOff >= 0) {
        outMaxHp = info.maxHpIsInt ? static_cast<float>(mem::Read<int32_t>(base + info.maxHpOff))
                                   : mem::Read<float>(base + info.maxHpOff);
    } else {
        outMaxHp = 100.0f;
    }

    return outMaxHp > 0.0f && outHp >= 0.0f && outHp <= 100000.0f;
}

std::string GetActorWeaponName(const UObject* actor) {
    if (!mem::IsValidPtr(actor) || !mem::IsValidPtr(actor->ClassPrivate)) return "";
    const auto& info = GetCharPropOffsets(actor->ClassPrivate);
    if (info.weaponOff < 0) return "";

    UObject* weaponObj = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(actor) + info.weaponOff);
    if (!mem::IsValidPtr(weaponObj)) return "";

    std::string cls = weaponObj->GetClassNameStr();
    if (cls.empty()) return "";

    // Strip common UE Blueprint suffixes/prefixes for cleaner display
    if (cls.size() > 2 && cls.substr(cls.size() - 2) == "_C") {
        cls.resize(cls.size() - 2);
    }
    for (const char* prefix : {"PoliceGun_", "BP_Weapon_", "BP_Gun_", "BP_"}) {
        size_t plen = std::strlen(prefix);
        if (cls.rfind(prefix, 0) == 0) {
            cls = cls.substr(plen);
            break;
        }
    }
    return cls;
}

struct BonePair {
    FName child;
    FName parent;
};

struct CachedSkeleton {
    std::vector<FName> uniqueBones;
    std::vector<std::pair<size_t, size_t>> edges;
};

static bool IsMajorSkeletonBone(const std::string& lowerBone) {
    if (lowerBone.find("ik") != std::string::npos ||
        lowerBone.find("twist") != std::string::npos ||
        lowerBone.find("weapon") != std::string::npos ||
        lowerBone.find("thumb") != std::string::npos ||
        lowerBone.find("index") != std::string::npos ||
        lowerBone.find("middle") != std::string::npos ||
        lowerBone.find("ring") != std::string::npos ||
        lowerBone.find("pinky") != std::string::npos ||
        lowerBone.find("finger") != std::string::npos ||
        lowerBone.find("toe") != std::string::npos ||
        lowerBone.find("root") != std::string::npos ||
        lowerBone.find("attach") != std::string::npos) {
        return false;
    }
    return true;
}

bool GetMeshSkeletonSegments(UObject* mesh, std::vector<std::pair<FVector, FVector>>& outSegments) {
    outSegments.clear();
    if (!mem::IsValidPtr(mesh) || !mem::IsValidPtr(mesh->ClassPrivate)) return false;

    static UObject* fnGetNumBones = nullptr;
    static UObject* fnGetBoneName = nullptr;
    static UObject* fnGetParentBone = nullptr;
    static UObject* fnGetSocketLoc = nullptr;
    static int32_t skelMeshOff = -1;

    if (!mem::IsValidPtr(fnGetNumBones)) fnGetNumBones = FindFunctionInClass(mesh->ClassPrivate, "GetNumBones");
    if (!mem::IsValidPtr(fnGetBoneName)) fnGetBoneName = FindFunctionInClass(mesh->ClassPrivate, "GetBoneName");
    if (!mem::IsValidPtr(fnGetParentBone)) fnGetParentBone = FindFunctionInClass(mesh->ClassPrivate, "GetParentBone");
    if (!mem::IsValidPtr(fnGetSocketLoc)) fnGetSocketLoc = FindFunctionInClass(mesh->ClassPrivate, "GetSocketLocation");
    if (skelMeshOff < 0) skelMeshOff = FindPropertyOffset(mesh->ClassPrivate, "SkeletalMesh");

    if (!fnGetNumBones || !fnGetBoneName || !fnGetParentBone || !fnGetSocketLoc || skelMeshOff < 0) return false;

    UObject* skelAsset = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(mesh) + skelMeshOff);
    if (!mem::IsValidPtr(skelAsset)) return false;

    static std::unordered_map<UObject*, CachedSkeleton> skelCache;
    auto it = skelCache.find(skelAsset);
    if (it == skelCache.end()) {
        CachedSkeleton built{};

        struct { int32_t ReturnValue; } numParams{0};
        CallProcessEvent(mesh, fnGetNumBones, &numParams);
        int32_t numBones = std::clamp(numParams.ReturnValue, 0, 200);

        std::unordered_map<int32_t, size_t> fnameToIdx;
        auto getOrAdd = [&](FName fn) -> size_t {
            auto found = fnameToIdx.find(fn.ComparisonIndex);
            if (found != fnameToIdx.end()) return found->second;
            size_t idx = built.uniqueBones.size();
            built.uniqueBones.push_back(fn);
            fnameToIdx[fn.ComparisonIndex] = idx;
            return idx;
        };

        for (int32_t b = 0; b < numBones; ++b) {
            struct { int32_t BoneIndex; FName ReturnValue; } nameParams{b, {}};
            CallProcessEvent(mesh, fnGetBoneName, &nameParams);
            if (nameParams.ReturnValue.ComparisonIndex <= 0) continue;

            std::string bStr = ToLowerStr(GetNameByIndex(nameParams.ReturnValue.ComparisonIndex));
            if (!IsMajorSkeletonBone(bStr)) continue;

            struct { FName BoneName; FName ReturnValue; } parentParams{nameParams.ReturnValue, {}};
            CallProcessEvent(mesh, fnGetParentBone, &parentParams);
            if (parentParams.ReturnValue.ComparisonIndex <= 0) continue;

            std::string pStr = ToLowerStr(GetNameByIndex(parentParams.ReturnValue.ComparisonIndex));
            if (!IsMajorSkeletonBone(pStr)) continue;

            size_t cIdx = getOrAdd(nameParams.ReturnValue);
            size_t pIdx = getOrAdd(parentParams.ReturnValue);
            if (cIdx != pIdx) {
                built.edges.emplace_back(cIdx, pIdx);
            }
        }

        skelCache[skelAsset] = std::move(built);
        it = skelCache.find(skelAsset);
    }

    const CachedSkeleton& skel = it->second;
    if (skel.edges.empty()) return false;

    std::vector<FVector> bonePos(skel.uniqueBones.size());
    for (size_t i = 0; i < skel.uniqueBones.size(); ++i) {
        struct { FName InSocketName; FVector ReturnValue; } locParams{skel.uniqueBones[i], {}};
        CallProcessEvent(mesh, fnGetSocketLoc, &locParams);
        bonePos[i] = locParams.ReturnValue;
    }

    outSegments.reserve(skel.edges.size());
    for (const auto& [cIdx, pIdx] : skel.edges) {
        outSegments.emplace_back(bonePos[cIdx], bonePos[pIdx]);
    }
    return true;
}

bool GetActorBonePosition(const UObject* actor, bool head, FVector& outPos) {
    UObject* mesh = GetActorMesh(actor);
    if (!mem::IsValidPtr(mesh) || !mem::IsValidPtr(mesh->ClassPrivate)) return false;

    static UObject* fnGetNumBones = nullptr;
    static UObject* fnGetBoneName = nullptr;
    static UObject* fnGetSocketLoc = nullptr;
    static int32_t skelMeshOff = -1;

    if (!mem::IsValidPtr(fnGetNumBones)) fnGetNumBones = FindFunctionInClass(mesh->ClassPrivate, "GetNumBones");
    if (!mem::IsValidPtr(fnGetBoneName)) fnGetBoneName = FindFunctionInClass(mesh->ClassPrivate, "GetBoneName");
    if (!mem::IsValidPtr(fnGetSocketLoc)) fnGetSocketLoc = FindFunctionInClass(mesh->ClassPrivate, "GetSocketLocation");
    if (skelMeshOff < 0) skelMeshOff = FindPropertyOffset(mesh->ClassPrivate, "SkeletalMesh");

    if (!fnGetNumBones || !fnGetBoneName || !fnGetSocketLoc || skelMeshOff < 0) return false;

    UObject* skelAsset = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(mesh) + skelMeshOff);
    if (!mem::IsValidPtr(skelAsset)) return false;

    struct TargetBones {
        FName headBone{};
        FName chestBone{};
        bool resolved = false;
    };
    static std::unordered_map<UObject*, TargetBones> boneCache;
    auto& entry = boneCache[skelAsset];

    if (!entry.resolved) {
        struct { int32_t ReturnValue; } numP{0};
        CallProcessEvent(mesh, fnGetNumBones, &numP);
        int32_t numBones = std::clamp(numP.ReturnValue, 0, 200);

        for (int32_t b = 0; b < numBones; ++b) {
            struct { int32_t BoneIndex; FName ReturnValue; } nameP{b, {}};
            CallProcessEvent(mesh, fnGetBoneName, &nameP);
            if (nameP.ReturnValue.ComparisonIndex <= 0) continue;

            std::string bStr = ToLowerStr(GetNameByIndex(nameP.ReturnValue.ComparisonIndex));
            if (entry.headBone.ComparisonIndex <= 0 && bStr.find("head") != std::string::npos) {
                entry.headBone = nameP.ReturnValue;
            }
            if (bStr == "spine_03" || bStr == "spine_02" || bStr.find("chest") != std::string::npos ||
                (entry.chestBone.ComparisonIndex <= 0 && bStr.find("spine") != std::string::npos)) {
                entry.chestBone = nameP.ReturnValue;
            }
        }
        entry.resolved = true;
    }

    FName target = head ? entry.headBone : entry.chestBone;
    if (target.ComparisonIndex <= 0) return false;

    struct { FName InSocketName; FVector ReturnValue; } locP{target, {}};
    CallProcessEvent(mesh, fnGetSocketLoc, &locP);
    outPos = locP.ReturnValue;
    return (std::abs(outPos.X) > 0.1f || std::abs(outPos.Y) > 0.1f || std::abs(outPos.Z) > 0.1f);
}

void ApplyMeshChams(UObject* mesh, bool customDepth, int32_t stencilVal) {
    if (!mem::IsValidPtr(mesh) || !mem::IsValidPtr(mesh->ClassPrivate)) return;

    static UObject* fnSetCustomDepth = nullptr;
    static UObject* fnSetStencil = nullptr;

    if (!mem::IsValidPtr(fnSetCustomDepth)) fnSetCustomDepth = FindFunctionInClass(mesh->ClassPrivate, "SetRenderCustomDepth");
    if (!mem::IsValidPtr(fnSetStencil)) fnSetStencil = FindFunctionInClass(mesh->ClassPrivate, "SetCustomDepthStencilValue");

    if (fnSetCustomDepth) {
        struct { bool bValue; } p{customDepth};
        CallProcessEvent(mesh, fnSetCustomDepth, &p);
    }
    if (customDepth && fnSetStencil) {
        struct { int32_t Value; } p{stencilVal};
        CallProcessEvent(mesh, fnSetStencil, &p);
    }
}

void UpdateAirbrake(bool enabled, float speed, float deltaSeconds) {
    static bool wasEnabled = false;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    static int32_t cmcOff = -1;
    static int32_t velOff = -1;
    static int32_t modeOff = -1;
    if (cmcOff < 0) cmcOff = FindPropertyOffset(pawn->ClassPrivate, "CharacterMovement");

    UObject* cmc = (cmcOff > 0) ? mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + cmcOff) : nullptr;
    if (mem::IsValidPtr(cmc)) {
        if (velOff < 0) velOff = FindPropertyOffset(cmc->ClassPrivate, "Velocity");
        if (modeOff < 0) modeOff = FindPropertyOffset(cmc->ClassPrivate, "MovementMode");
    }

    if (!enabled) {
        if (wasEnabled && mem::IsValidPtr(cmc) && modeOff > 0) {
            // Restore MOVE_Walking (1)
            *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(cmc) + modeOff) = 1;
        }
        wasEnabled = false;
        return;
    }

    wasEnabled = true;

    if (mem::IsValidPtr(cmc)) {
        if (modeOff > 0) {
            // MOVE_Flying (5) prevents falling/ground friction
            *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(cmc) + modeOff) = 5;
        }
        if (velOff > 0) {
            *reinterpret_cast<FVector*>(reinterpret_cast<uintptr_t>(cmc) + velOff) = {0.0f, 0.0f, 0.0f};
        }
    }

    FMinimalViewInfo pov{};
    if (!GetCameraPOV(pov)) return;

    FVector curLoc{};
    if (!GetActorLocation(pawn, curLoc)) return;

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float pitch = pov.Rotation.Pitch * kDegToRad;
    float yaw = pov.Rotation.Yaw * kDegToRad;
    float cp = std::cos(pitch);

    FVector forward{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
    FVector right{-std::sin(yaw), std::cos(yaw), 0.0f};

    FVector move{0.0f, 0.0f, 0.0f};
    if (GetAsyncKeyState('W') & 0x8000) { move.X += forward.X; move.Y += forward.Y; move.Z += forward.Z; }
    if (GetAsyncKeyState('S') & 0x8000) { move.X -= forward.X; move.Y -= forward.Y; move.Z -= forward.Z; }
    if (GetAsyncKeyState('D') & 0x8000) { move.X += right.X; move.Y += right.Y; }
    if (GetAsyncKeyState('A') & 0x8000) { move.X -= right.X; move.Y -= right.Y; }
    if (GetAsyncKeyState(VK_SPACE) & 0x8000) { move.Z += 1.0f; }
    if (GetAsyncKeyState(VK_LCONTROL) & 0x8000) { move.Z -= 1.0f; }

    float len = std::sqrt(move.X * move.X + move.Y * move.Y + move.Z * move.Z);
    if (len > 0.001f) {
        float mult = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) ? 2.5f : 1.0f;
        float step = (speed * mult * deltaSeconds) / len;
        FVector nextLoc{
            curLoc.X + move.X * step,
            curLoc.Y + move.Y * step,
            curLoc.Z + move.Z * step
        };
        SetActorLocation(pawn, nextLoc);
    }
}

void UpdateFOV(bool enabled, float fov) {
    static bool wasEnabled = false;
    if (!enabled && !wasEnabled) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;

    static UObject* fnFOV = nullptr;
    if (!mem::IsValidPtr(fnFOV)) {
        fnFOV = FindFunctionInClass(pc->ClassPrivate, "FOV");
    }

    if (fnFOV) {
        struct { float NewFOV; } params{enabled ? fov : 0.0f};
        CallProcessEvent(pc, fnFOV, &params);
    }

    wasEnabled = enabled;
}

static UObject* FindPawnCameraComponent(UObject* pawn);

void UpdateThirdPerson(bool enabled) {
    static bool wasEnabled = false;
    static UObject* savedCam = nullptr;
    static FVector savedRelLoc{0.0f, 0.0f, 0.0f};

    if (!enabled && !wasEnabled) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    UObject* camComp = FindPawnCameraComponent(pawn);
    if (!mem::IsValidPtr(camComp)) {
        static int32_t ownedCompOff = -1;
        if (ownedCompOff < 0) ownedCompOff = FindPropertyOffset(pawn->ClassPrivate, "BlueprintCreatedComponents");
        if (ownedCompOff > 0) {
            auto comps = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(pawn) + ownedCompOff);
            if (comps.Count > 0 && comps.Count < 256 && mem::IsValidPtr(comps.Data)) {
                for (int32_t i = 0; i < comps.Count; ++i) {
                    UObject* c = comps.Data[i];
                    if (!mem::IsValidPtr(c)) continue;
                    std::string cls = ToLowerStr(c->GetClassNameStr());
                    if (cls.find("cameracomponent") != std::string::npos) {
                        camComp = c;
                        break;
                    }
                }
            }
        }
    }

    if (!mem::IsValidPtr(camComp)) return;

    static UObject* fnSetWorldLoc = nullptr;
    static UObject* fnSetRelLoc = nullptr;
    if (!mem::IsValidPtr(fnSetWorldLoc)) fnSetWorldLoc = FindFunctionInClass(camComp->ClassPrivate, "K2_SetWorldLocation");
    if (!mem::IsValidPtr(fnSetRelLoc)) fnSetRelLoc = FindFunctionInClass(camComp->ClassPrivate, "K2_SetRelativeLocation");

    UObject* mesh = GetActorMesh(pawn);
    static UObject* fnSetOwnerNoSee = nullptr;
    if (mesh && !mem::IsValidPtr(fnSetOwnerNoSee)) {
        fnSetOwnerNoSee = FindFunctionInClass(mesh->ClassPrivate, "SetOwnerNoSee");
    }

    if (!enabled) {
        if (wasEnabled) {
            if (savedCam == camComp && fnSetRelLoc) {
                struct {
                    FVector NewLocation;
                    bool bSweep;
                    uint8_t Pad1[3];
                    uint8_t SweepHitResult[0x90];
                    bool bTeleport;
                    uint8_t Pad2[7];
                } p{};
                p.NewLocation = savedRelLoc;
                p.bTeleport = true;
                CallProcessEvent(camComp, fnSetRelLoc, &p);
            }
            if (mesh && fnSetOwnerNoSee) {
                struct { bool bNewOwnerNoSee; } p{true};
                CallProcessEvent(mesh, fnSetOwnerNoSee, &p);
            }
        }
        wasEnabled = false;
        savedCam = nullptr;
        return;
    }

    FMinimalViewInfo pov{};
    if (!GetCameraPOV(pov)) return;

    FVector pawnLoc{};
    if (!GetActorLocation(pawn, pawnLoc)) return;

    if (!wasEnabled || savedCam != camComp) {
        savedCam = camComp;
        savedRelLoc = mem::Read<FVector>(reinterpret_cast<uintptr_t>(camComp) + g_Offsets.SceneComp_RelativeLocation);
        if (mesh && fnSetOwnerNoSee) {
            struct { bool bNewOwnerNoSee; } p{false};
            CallProcessEvent(mesh, fnSetOwnerNoSee, &p);
        }
        wasEnabled = true;
    }

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float pitch = pov.Rotation.Pitch * kDegToRad;
    float yaw = pov.Rotation.Yaw * kDegToRad;
    float cp = std::cos(pitch);

    FVector forward{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
    FVector right{-std::sin(yaw), std::cos(yaw), 0.0f};

    // PUBG-style over-the-right-shoulder world position behind head (clamped above floor)
    float camZ = std::max(pawnLoc.Z - 10.0f, pawnLoc.Z + 68.0f - forward.Z * 140.0f);
    FVector tpWorld{
        pawnLoc.X - forward.X * 140.0f + right.X * 30.0f,
        pawnLoc.Y - forward.Y * 140.0f + right.Y * 30.0f,
        camZ
    };

    if (fnSetWorldLoc) {
        struct {
            FVector NewLocation;
            bool bSweep;
            uint8_t Pad1[3];
            uint8_t SweepHitResult[0x90];
            bool bTeleport;
            uint8_t Pad2[7];
        } p{};
        p.NewLocation = tpWorld;
        p.bTeleport = true;
        CallProcessEvent(camComp, fnSetWorldLoc, &p);
    }
}

static UObject* FindPawnCameraComponent(UObject* pawn) {
    if (!mem::IsValidPtr(pawn)) return nullptr;
    for (const UStruct* s = pawn->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
        for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
            std::string fClassName;
            if (mem::IsValidPtr(f->ClassPrivate)) {
                fClassName = ToLowerStr(GetNameByIndex(*reinterpret_cast<const int32_t*>(f->ClassPrivate)));
            }
            if (fClassName.find("object") == std::string::npos) continue;

            auto prop = reinterpret_cast<const FProperty*>(f);
            UObject* candidate = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + prop->Offset_Internal);
            if (!mem::IsValidPtr(candidate)) continue;

            std::string cls = ToLowerStr(candidate->GetClassNameStr());
            if (cls.find("cameracomponent") != std::string::npos) {
                return candidate;
            }
        }
    }
    return nullptr;
}

void UpdateFreecam(bool enabled, float speed, float deltaSeconds, bool teleportOnExit) {
    static bool wasEnabled = false;
    static FVector freecamPos{0.0f, 0.0f, 0.0f};
    static FVector savedRelLoc{0.0f, 0.0f, 0.0f};
    static UObject* savedCam = nullptr;

    if (!enabled && !wasEnabled) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    UObject* camComp = FindPawnCameraComponent(pawn);
    if (!mem::IsValidPtr(camComp)) return;

    static int32_t cmcOff = -1;
    static int32_t modeOff = -1;
    static int32_t velOff = -1;
    if (cmcOff < 0) cmcOff = FindPropertyOffset(pawn->ClassPrivate, "CharacterMovement");
    UObject* cmc = (cmcOff > 0) ? mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + cmcOff) : nullptr;
    if (mem::IsValidPtr(cmc)) {
        if (modeOff < 0) modeOff = FindPropertyOffset(cmc->ClassPrivate, "MovementMode");
        if (velOff < 0) velOff = FindPropertyOffset(cmc->ClassPrivate, "Velocity");
    }

    static UObject* fnSetWorldLoc = nullptr;
    static UObject* fnSetRelLoc = nullptr;
    if (!mem::IsValidPtr(fnSetWorldLoc)) fnSetWorldLoc = FindFunctionInClass(camComp->ClassPrivate, "K2_SetWorldLocation");
    if (!mem::IsValidPtr(fnSetRelLoc)) fnSetRelLoc = FindFunctionInClass(camComp->ClassPrivate, "K2_SetRelativeLocation");

    if (!enabled) {
        if (wasEnabled) {
            if (savedCam == camComp && fnSetRelLoc) {
                struct {
                    FVector NewLocation;
                    bool bSweep;
                    uint8_t Pad1[3];
                    uint8_t SweepHitResult[0x90];
                    bool bTeleport;
                    uint8_t Pad2[7];
                } p{};
                p.NewLocation = savedRelLoc;
                p.bTeleport = true;
                CallProcessEvent(camComp, fnSetRelLoc, &p);
            }
            if (mem::IsValidPtr(cmc) && modeOff > 0) {
                *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(cmc) + modeOff) = 1; // MOVE_Walking
            }
            if (teleportOnExit) {
                SetActorLocation(pawn, freecamPos);
            }
        }
        wasEnabled = false;
        savedCam = nullptr;
        return;
    }

    FMinimalViewInfo pov{};
    if (!GetCameraPOV(pov)) return;

    if (!wasEnabled || savedCam != camComp) {
        savedCam = camComp;
        savedRelLoc = mem::Read<FVector>(reinterpret_cast<uintptr_t>(camComp) + g_Offsets.SceneComp_RelativeLocation);
        freecamPos = pov.Location;
        wasEnabled = true;
    }

    // Freeze pawn while in freecam
    if (mem::IsValidPtr(cmc)) {
        if (modeOff > 0) *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(cmc) + modeOff) = 0; // MOVE_None
        if (velOff > 0) *reinterpret_cast<FVector*>(reinterpret_cast<uintptr_t>(cmc) + velOff) = {0.0f, 0.0f, 0.0f};
    }

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float pitch = pov.Rotation.Pitch * kDegToRad;
    float yaw = pov.Rotation.Yaw * kDegToRad;
    float cp = std::cos(pitch);

    FVector forward{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
    FVector right{-std::sin(yaw), std::cos(yaw), 0.0f};

    FVector move{0.0f, 0.0f, 0.0f};
    if (GetAsyncKeyState('W') & 0x8000) { move.X += forward.X; move.Y += forward.Y; move.Z += forward.Z; }
    if (GetAsyncKeyState('S') & 0x8000) { move.X -= forward.X; move.Y -= forward.Y; move.Z -= forward.Z; }
    if (GetAsyncKeyState('D') & 0x8000) { move.X += right.X; move.Y += right.Y; }
    if (GetAsyncKeyState('A') & 0x8000) { move.X -= right.X; move.Y -= right.Y; }
    if (GetAsyncKeyState(VK_SPACE) & 0x8000) { move.Z += 1.0f; }
    if (GetAsyncKeyState(VK_LCONTROL) & 0x8000) { move.Z -= 1.0f; }

    float len = std::sqrt(move.X * move.X + move.Y * move.Y + move.Z * move.Z);
    if (len > 0.001f) {
        float mult = (GetAsyncKeyState(VK_LSHIFT) & 0x8000) ? 2.5f : 1.0f;
        float step = (speed * mult * deltaSeconds) / len;
        freecamPos.X += move.X * step;
        freecamPos.Y += move.Y * step;
        freecamPos.Z += move.Z * step;
    }

    if (fnSetWorldLoc) {
        struct {
            FVector NewLocation;
            bool bSweep;
            uint8_t Pad1[3];
            uint8_t SweepHitResult[0x90];
            bool bTeleport;
            uint8_t Pad2[7];
        } p{};
        p.NewLocation = freecamPos;
        p.bTeleport = true;
        CallProcessEvent(camComp, fnSetWorldLoc, &p);
    }
}

void UpdateDisableSecurity(bool enabled) {
    static bool wasEnabled = false;
    if (!enabled && !wasEnabled) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;

    UObject* level = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_PersistentLevel);
    if (!mem::IsValidPtr(level)) return;

    auto actors = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(level) + g_Offsets.Level_Actors);
    if (actors.Count <= 0 || actors.Count > 20000 || !mem::IsValidPtr(actors.Data)) return;

    static UObject* fnSetTickEnabled = nullptr;

    for (int32_t i = 0; i < actors.Count; ++i) {
        UObject* actor = actors.Data[i];
        if (!mem::IsValidPtr(actor)) continue;

        std::string cls = ToLowerStr(actor->GetClassNameStr());
        if (cls.empty()) continue;

        bool isSecurity =
            (cls.find("camerabp") != std::string::npos ||
             cls.find("bp_prop_camera") != std::string::npos ||
             cls.find("securitycam") != std::string::npos ||
             cls.find("guardmanager") != std::string::npos ||
             cls.find("policewavespawner") != std::string::npos ||
             cls.find("npc_guard") != std::string::npos ||
             cls.find("halloweenguard") != std::string::npos ||
             cls.find("security_guard") != std::string::npos ||
             cls.find("npc_police") != std::string::npos ||
             cls.find("ghoulpolice") != std::string::npos ||
             cls.find("npc_interceptor") != std::string::npos ||
             cls.find("powerboxdefuser") != std::string::npos) &&
            cls.find("cameramanager") == std::string::npos;

        if (!isSecurity) continue;

        if (!mem::IsValidPtr(fnSetTickEnabled)) {
            fnSetTickEnabled = FindFunctionInClass(actor->ClassPrivate, "SetActorTickEnabled");
        }
        if (fnSetTickEnabled) {
            struct { bool bEnabled; } p{!enabled};
            CallProcessEvent(actor, fnSetTickEnabled, &p);
        }
    }

    wasEnabled = enabled;
}

static void CollectHeldWeaponActors(UObject* pawn, std::vector<UObject*>& outWeapons) {
    outWeapons.clear();
    if (!mem::IsValidPtr(pawn)) return;

    auto addUnique = [&](UObject* obj) {
        if (!mem::IsValidPtr(obj) || obj == pawn) return;
        for (UObject* existing : outWeapons) {
            if (existing == obj) return;
        }
        outWeapons.push_back(obj);
    };

    // 1. Check Pawn properties referencing weapon/gun/equipped/slot actors
    for (const UStruct* s = pawn->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
        for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
            std::string fClassName;
            if (mem::IsValidPtr(f->ClassPrivate)) {
                fClassName = ToLowerStr(GetNameByIndex(*reinterpret_cast<const int32_t*>(f->ClassPrivate)));
            }
            if (fClassName.find("object") == std::string::npos) continue;

            std::string fName = ToLowerStr(GetNameByIndex(f->NamePrivate.ComparisonIndex));
            if (fName.find("weapon") == std::string::npos &&
                fName.find("gun") == std::string::npos &&
                fName.find("equipped") == std::string::npos &&
                fName.find("slot") == std::string::npos &&
                fName.find("held") == std::string::npos &&
                fName.find("primary") == std::string::npos &&
                fName.find("secondary") == std::string::npos) {
                continue;
            }

            auto prop = reinterpret_cast<const FProperty*>(f);
            UObject* candidate = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + prop->Offset_Internal);
            if (!mem::IsValidPtr(candidate)) continue;
            std::string cls = ToLowerStr(candidate->GetClassNameStr());
            if (cls.find("component") != std::string::npos || cls.find("anim") != std::string::npos) continue;
            addUnique(candidate);
        }
    }

    // 2. Also check Pawn's Children (AActor::Children at +0x140 in UE4.27) for attached gun actors
    static int32_t childrenOff = -1;
    if (childrenOff < 0) childrenOff = FindPropertyOffset(pawn->ClassPrivate, "Children");
    if (childrenOff > 0) {
        auto children = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(pawn) + childrenOff);
        if (children.Count > 0 && children.Count < 64 && mem::IsValidPtr(children.Data)) {
            for (int32_t i = 0; i < children.Count; ++i) {
                UObject* child = children.Data[i];
                if (!mem::IsValidPtr(child)) continue;
                std::string cls = ToLowerStr(child->GetClassNameStr());
                if (cls.find("gun") != std::string::npos ||
                    cls.find("wep") != std::string::npos ||
                    cls.find("weapon") != std::string::npos ||
                    cls.find("rifle") != std::string::npos ||
                    cls.find("pistol") != std::string::npos ||
                    cls.find("shotgun") != std::string::npos ||
                    cls.find("smg") != std::string::npos) {
                    addUnique(child);
                }
            }
        }
    }
}

void UpdateWeaponMods(const WeaponModSettings& settings) {
    if (!settings.infiniteAmmo && !settings.noRecoil && !settings.noSpread &&
        !settings.fullAuto && !settings.rapidFire && !settings.customDamage) {
        return;
    }

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    std::vector<UObject*> weapons;
    CollectHeldWeaponActors(pawn, weapons);

    for (UObject* wep : weapons) {
        uintptr_t base = reinterpret_cast<uintptr_t>(wep);
        for (const UStruct* s = wep->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
            for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
                std::string fName = ToLowerStr(GetNameByIndex(f->NamePrivate.ComparisonIndex));
                if (fName.empty()) continue;

                std::string fClassName;
                if (mem::IsValidPtr(f->ClassPrivate)) {
                    fClassName = ToLowerStr(GetNameByIndex(*reinterpret_cast<const int32_t*>(f->ClassPrivate)));
                }

                auto prop = reinterpret_cast<const FProperty*>(f);
                uintptr_t addr = base + prop->Offset_Internal;
                bool isFloat = (fClassName.find("float") != std::string::npos);
                bool isInt = (fClassName.find("int") != std::string::npos);
                bool isBool = (fClassName.find("bool") != std::string::npos);

                if (settings.infiniteAmmo && (isInt || isFloat) &&
                    (fName.find("ammo") != std::string::npos || fName.find("mag") != std::string::npos || fName.find("bullet") != std::string::npos) &&
                    fName.find("max") == std::string::npos) {
                    if (isInt) *reinterpret_cast<int32_t*>(addr) = 999;
                    else *reinterpret_cast<float*>(addr) = 999.0f;
                }

                if (settings.noRecoil && isFloat &&
                    (fName.find("recoil") != std::string::npos || fName.find("kick") != std::string::npos)) {
                    *reinterpret_cast<float*>(addr) = 0.0f;
                }

                if (settings.noSpread && isFloat &&
                    (fName.find("spread") != std::string::npos || fName.find("bloom") != std::string::npos)) {
                    *reinterpret_cast<float*>(addr) = 0.0f;
                }

                if (settings.fullAuto && isBool &&
                    (fName.find("auto") != std::string::npos)) {
                    *reinterpret_cast<bool*>(addr) = true;
                }

                if (settings.rapidFire && isFloat &&
                    (fName.find("firedelay") != std::string::npos || fName.find("shotdelay") != std::string::npos ||
                     fName.find("cooldown") != std::string::npos)) {
                    *reinterpret_cast<float*>(addr) = std::max(0.08f, settings.fireDelay);
                }

                if (settings.customDamage && (isFloat || isInt) &&
                    fName.find("damage") != std::string::npos) {
                    if (isInt) *reinterpret_cast<int32_t*>(addr) = static_cast<int32_t>(settings.damageValue);
                    else *reinterpret_cast<float*>(addr) = settings.damageValue;
                }
            }
        }
    }
}

std::string GetHeldWeaponsSummary() {
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return "Not in-game.";
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return "No GameInstance.";
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return "No LocalPlayer.";
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return "No LocalPlayer.";
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return "No PlayerController.";
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return "No Pawn.";

    std::vector<UObject*> weapons;
    CollectHeldWeaponActors(pawn, weapons);
    if (weapons.empty()) return "No weapon actor detected on pawn.";

    std::string out;
    for (size_t i = 0; i < weapons.size(); ++i) {
        if (i > 0) out += "\n";
        out += "[" + std::to_string(i + 1) + "] " + weapons[i]->GetClassNameStr();
    }
    return out;
}

static UObject* FindSkeletalMeshByName(const std::string& exactName) {
    if (!g_GObjects) return nullptr;

    struct FUObjectItem {
        UObject* Object;
        int32_t Flags;
        int32_t ClusterRootIndex;
        int32_t SerialNumber;
    };

    auto chunks = *reinterpret_cast<FUObjectItem***>(g_GObjects);
    int32_t numElements = *reinterpret_cast<int32_t*>(g_GObjects + 0x14);
    if (!mem::IsValidPtr(chunks) || numElements <= 0 || numElements > 2000000) return nullptr;

    for (int32_t i = 0; i < numElements; ++i) {
        FUObjectItem* chunk = chunks[i / 65536];
        if (!mem::IsValidPtr(chunk)) continue;
        UObject* obj = chunk[i % 65536].Object;
        if (!mem::IsValidPtr(obj) || (obj->ObjectFlags & 0x10) != 0) continue; // skip CDOs
        if (obj->GetClassNameStr() != "SkeletalMesh") continue;
        if (obj->GetName() == exactName) return obj;
    }
    return nullptr;
}

std::vector<std::string> GetLoadedWeaponMeshes() {
    std::vector<std::string> out;
    if (!g_GObjects) return out;

    struct FUObjectItem {
        UObject* Object;
        int32_t Flags;
        int32_t ClusterRootIndex;
        int32_t SerialNumber;
    };

    auto chunks = *reinterpret_cast<FUObjectItem***>(g_GObjects);
    int32_t numElements = *reinterpret_cast<int32_t*>(g_GObjects + 0x14);
    if (!mem::IsValidPtr(chunks) || numElements <= 0 || numElements > 2000000) return out;

    for (int32_t i = 0; i < numElements; ++i) {
        FUObjectItem* chunk = chunks[i / 65536];
        if (!mem::IsValidPtr(chunk)) continue;
        UObject* obj = chunk[i % 65536].Object;
        if (!mem::IsValidPtr(obj) || (obj->ObjectFlags & 0x10) != 0) continue;
        if (obj->GetClassNameStr() != "SkeletalMesh") continue;

        std::string name = obj->GetName();
        std::string lower = ToLowerStr(name);
        if (lower.find("gun") != std::string::npos ||
            lower.find("wep") != std::string::npos ||
            lower.find("rifle") != std::string::npos ||
            lower.find("pistol") != std::string::npos ||
            lower.find("shotgun") != std::string::npos ||
            lower.find("smg") != std::string::npos ||
            lower.find("sniper") != std::string::npos ||
            lower.find("m4") != std::string::npos ||
            lower.find("mk47") != std::string::npos ||
            lower.find("m1911") != std::string::npos ||
            lower.find("glock") != std::string::npos ||
            lower.find("sawed") != std::string::npos) {
            out.push_back(name);
        }
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool ApplyWeaponModel(const std::string& meshName) {
    UObject* newMesh = FindSkeletalMeshByName(meshName);
    if (!mem::IsValidPtr(newMesh)) return false;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return false;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return false;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return false;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return false;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return false;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return false;

    std::vector<UObject*> weapons;
    CollectHeldWeaponActors(pawn, weapons);
    if (weapons.empty()) return false;

    bool applied = false;
    for (UObject* wep : weapons) {
        UObject* skelComp = GetActorMesh(wep);
        if (!mem::IsValidPtr(skelComp)) {
            // Scan weapon properties for a SkeletalMeshComponent
            for (const UStruct* s = wep->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
                for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
                    auto prop = reinterpret_cast<const FProperty*>(f);
                    UObject* cand = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(wep) + prop->Offset_Internal);
                    if (mem::IsValidPtr(cand) && ToLowerStr(cand->GetClassNameStr()).find("skeletalmeshcomponent") != std::string::npos) {
                        skelComp = cand;
                        break;
                    }
                }
                if (skelComp) break;
            }
        }
        if (!mem::IsValidPtr(skelComp)) continue;

        UObject* fnSetSkel = FindFunctionInClass(skelComp->ClassPrivate, "SetSkeletalMesh");
        if (fnSetSkel) {
            struct {
                UObject* NewMesh;
                bool bReinitPose;
                uint8_t Pad[7];
            } p{newMesh, true, {}};
            CallProcessEvent(skelComp, fnSetSkel, &p);
            applied = true;
        }
    }
    return applied;
}

GameThreadActions& GetGameThreadActions() {
    return g_Actions;
}

void UpdateGodmodeAndHeal(bool godmode, bool& pendingHeal) {
    static bool wasGodmode = false;
    if (!godmode && !wasGodmode && !pendingHeal) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    static UObject* fnSetCanBeDamaged = nullptr;
    if (!mem::IsValidPtr(fnSetCanBeDamaged)) {
        fnSetCanBeDamaged = FindFunctionInClass(pawn->ClassPrivate, "SetCanBeDamaged");
    }

    if (godmode || wasGodmode) {
        if (fnSetCanBeDamaged) {
            struct { bool bNewCanBeDamaged; } p{!godmode};
            CallProcessEvent(pawn, fnSetCanBeDamaged, &p);
        }
        wasGodmode = godmode;
    }

    if (godmode || pendingHeal) {
        const auto& info = GetCharPropOffsets(pawn->ClassPrivate);
        if (info.hpOff >= 0) {
            uintptr_t base = reinterpret_cast<uintptr_t>(pawn);
            float targetHp = 100.0f;
            if (info.maxHpOff >= 0) {
                targetHp = info.maxHpIsInt ? static_cast<float>(mem::Read<int32_t>(base + info.maxHpOff))
                                           : mem::Read<float>(base + info.maxHpOff);
                if (targetHp <= 0.0f) targetHp = 100.0f;
            }
            if (info.hpIsInt) {
                *reinterpret_cast<int32_t*>(base + info.hpOff) = static_cast<int32_t>(targetHp);
            } else {
                *reinterpret_cast<float*>(base + info.hpOff) = targetHp;
            }
        }
        pendingHeal = false;
    }
}

bool GetControlRotation(FRotator& outRot) {
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return false;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return false;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return false;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return false;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return false;

    static UObject* fnGetRot = nullptr;
    if (!mem::IsValidPtr(fnGetRot)) fnGetRot = FindFunctionInClass(pc->ClassPrivate, "GetControlRotation");
    if (!fnGetRot) return false;

    struct { FRotator ReturnValue; } p{};
    CallProcessEvent(pc, fnGetRot, &p);
    outRot = p.ReturnValue;
    return true;
}

void SetControlRotation(const FRotator& rot) {
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;

    static UObject* fnSetRot = nullptr;
    if (!mem::IsValidPtr(fnSetRot)) fnSetRot = FindFunctionInClass(pc->ClassPrivate, "SetControlRotation");
    if (!fnSetRot) return;

    struct { FRotator NewRotation; } p{rot};
    CallProcessEvent(pc, fnSetRot, &p);
}

void ApplyPointWallDamage(UObject* targetActor, float damage) {
    if (!mem::IsValidPtr(targetActor)) return;

    // Directly reduce Health/HP property so Blueprint NPCs always take damage
    if (mem::IsValidPtr(targetActor->ClassPrivate)) {
        const auto& info = GetCharPropOffsets(targetActor->ClassPrivate);
        if (info.hpOff >= 0) {
            uintptr_t base = reinterpret_cast<uintptr_t>(targetActor);
            if (info.hpIsInt) {
                int32_t cur = mem::Read<int32_t>(base + info.hpOff);
                *reinterpret_cast<int32_t*>(base + info.hpOff) = std::max<int32_t>(0, cur - static_cast<int32_t>(damage));
            } else {
                float cur = mem::Read<float>(base + info.hpOff);
                *reinterpret_cast<float*>(base + info.hpOff) = std::max(0.0f, cur - damage);
            }
        }
    }

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);

    static UObject* gameplayStatics = nullptr;
    static UObject* fnApplyDamage = nullptr;
    if (!mem::IsValidPtr(gameplayStatics)) {
        gameplayStatics = FindObjectByName("Default__GameplayStatics");
    }
    if (mem::IsValidPtr(gameplayStatics) && !mem::IsValidPtr(fnApplyDamage)) {
        fnApplyDamage = FindFunctionInClass(gameplayStatics->ClassPrivate, "ApplyDamage");
    }
    if (!gameplayStatics || !fnApplyDamage) return;

    struct {
        UObject* DamagedActor;
        float BaseDamage;
        uint8_t Pad1[4];
        UObject* EventInstigator;
        UObject* DamageCauser;
        UObject* DamageTypeClass;
        float ReturnValue;
        uint8_t Pad2[4];
    } p{targetActor, damage, {}, pc, pawn, nullptr, 0.0f, {}};

    CallProcessEvent(gameplayStatics, fnApplyDamage, &p);
}

bool IsTargetVisible(const FVector& start, const FVector& end, const UObject* targetActor) {
    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return true;

    static UObject* kismetLib = nullptr;
    static UObject* fnLineTrace = nullptr;
    if (!mem::IsValidPtr(kismetLib)) kismetLib = FindObjectByName("Default__KismetSystemLibrary");
    if (mem::IsValidPtr(kismetLib) && !mem::IsValidPtr(fnLineTrace)) {
        fnLineTrace = FindFunctionInClass(kismetLib->ClassPrivate, "LineTraceSingle");
    }
    if (!kismetLib || !fnLineTrace) return true;

    struct LineTraceParams {
        UObject* WorldContextObject;
        FVector Start;
        FVector End;
        uint8_t TraceChannel;
        bool bTraceComplex;
        uint8_t Pad1[2];
        TArray<UObject*> ActorsToIgnore;
        uint8_t DrawDebugType;
        uint8_t Pad2[3];
        uint8_t OutHit[0x90];
        bool bIgnoreSelf;
        uint8_t Pad3[3];
        float TraceColor[4];
        float TraceHitColor[4];
        float DrawTime;
        bool ReturnValue;
        uint8_t Pad4[3];
    } params{};

    params.WorldContextObject = world;
    params.Start = start;
    params.End = end;
    params.TraceChannel = 0; // Visibility
    params.bTraceComplex = false;
    params.DrawDebugType = 0;
    params.bIgnoreSelf = true;

    CallProcessEvent(kismetLib, fnLineTrace, &params);
    if (!params.ReturnValue) return true; // Nothing blocked the ray

    // In UE4.27 FHitResult, Actor weak ptr is around +0x70; simpler: compare hit distance vs target distance
    // FHitResult::Time is at +0x04 (0.0..1.0)
    float hitTime = *reinterpret_cast<const float*>(params.OutHit + 0x04);
    return hitTime >= 0.92f;
}

void UpdateAntiAim(int mode, float spinSpeed, float manualYaw, float deltaSeconds) {
    static bool wasEnabled = false;
    static UObject* savedMesh = nullptr;
    static FRotator savedRelRot{0.0f, -90.0f, 0.0f};
    static float spinYaw = 0.0f;

    bool enabled = (mode > 0);
    if (!enabled && !wasEnabled) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    UObject* mesh = GetActorMesh(pawn);
    if (!mem::IsValidPtr(mesh)) return;

    static int32_t relRotOff = -1;
    if (relRotOff < 0) relRotOff = FindPropertyOffset(mesh->ClassPrivate, "RelativeRotation");
    static UObject* fnSetRelRot = nullptr;
    if (!mem::IsValidPtr(fnSetRelRot)) fnSetRelRot = FindFunctionInClass(mesh->ClassPrivate, "K2_SetRelativeRotation");
    if (!fnSetRelRot) return;

    auto setMeshRot = [&](const FRotator& r) {
        struct {
            FRotator NewRotation;
            bool bSweep;
            uint8_t Pad1[3];
            uint8_t SweepHitResult[0x90];
            bool bTeleport;
            uint8_t Pad2[7];
        } p{};
        p.NewRotation = r;
        p.bTeleport = true;
        CallProcessEvent(mesh, fnSetRelRot, &p);
    };

    if (!enabled) {
        if (wasEnabled && savedMesh == mesh) {
            setMeshRot(savedRelRot);
        }
        wasEnabled = false;
        savedMesh = nullptr;
        return;
    }

    if (!wasEnabled || savedMesh != mesh) {
        savedMesh = mesh;
        if (relRotOff > 0) {
            savedRelRot = mem::Read<FRotator>(reinterpret_cast<uintptr_t>(mesh) + relRotOff);
        }
        wasEnabled = true;
    }

    float targetYaw = savedRelRot.Yaw;
    if (mode == 1) {
        spinYaw += spinSpeed * deltaSeconds;
        if (spinYaw >= 360.0f) spinYaw -= 360.0f;
        targetYaw = savedRelRot.Yaw + spinYaw;
    } else if (mode == 2) {
        targetYaw = savedRelRot.Yaw + manualYaw;
    }

    // Keep character upright (Yaw-only on Mesh)
    setMeshRot(FRotator{savedRelRot.Pitch, targetYaw, savedRelRot.Roll});
}

void UpdateWeaponChams(bool enabled, bool rgb, float timeSec) {
    static bool wasEnabled = false;
    static int32_t lastStencil = -1;
    if (!enabled && !wasEnabled) return;

    int32_t stencil = rgb ? (1 + (static_cast<int32_t>(timeSec * 4.0f) % 10)) : 2;
    if (enabled && wasEnabled && stencil == lastStencil) return;
    lastStencil = stencil;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    std::vector<UObject*> weapons;
    CollectHeldWeaponActors(pawn, weapons);

    for (UObject* wep : weapons) {
        UObject* skelComp = GetActorMesh(wep);
        if (!mem::IsValidPtr(skelComp)) {
            for (const UStruct* s = wep->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
                for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
                    auto prop = reinterpret_cast<const FProperty*>(f);
                    UObject* cand = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(wep) + prop->Offset_Internal);
                    if (mem::IsValidPtr(cand) && ToLowerStr(cand->GetClassNameStr()).find("meshcomponent") != std::string::npos) {
                        skelComp = cand;
                        break;
                    }
                }
                if (skelComp) break;
            }
        }
        if (mem::IsValidPtr(skelComp)) {
            ApplyMeshChams(skelComp, enabled, stencil);
        }
    }

    wasEnabled = enabled;
}

static void HsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
    float c = v * s;
    float x = c * (1.0f - std::abs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rp = 0, gp = 0, bp = 0;
    int sector = static_cast<int>(h * 6.0f) % 6;
    switch (sector) {
        case 0: rp = c; gp = x; bp = 0; break;
        case 1: rp = x; gp = c; bp = 0; break;
        case 2: rp = 0; gp = c; bp = x; break;
        case 3: rp = 0; gp = x; bp = c; break;
        case 4: rp = x; gp = 0; bp = c; break;
        case 5: rp = c; gp = 0; bp = x; break;
    }
    r = rp + m; g = gp + m; b = bp + m;
}

void UpdateSkyboxColor(bool enabled, bool rgb, float r, float g, float b, float timeSec) {
    static bool wasEnabled = false;
    static ULONGLONG lastUpdateMs = 0;
    if (!enabled && !wasEnabled) return;

    ULONGLONG now = GetTickCount64();
    if (enabled && wasEnabled && !rgb && (now - lastUpdateMs < 400)) return;
    if (enabled && rgb && (now - lastUpdateMs < 100)) return;
    lastUpdateMs = now;

    if (rgb) {
        float hue = std::fmod(timeSec * 0.25f, 1.0f);
        HsvToRgb(hue, 0.9f, 1.0f, r, g, b);
    }
    if (!enabled) {
        r = 1.0f; g = 1.0f; b = 1.0f;
    }

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* level = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_PersistentLevel);
    if (!mem::IsValidPtr(level)) return;

    auto actors = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(level) + g_Offsets.Level_Actors);
    if (actors.Count <= 0 || actors.Count > 20000 || !mem::IsValidPtr(actors.Data)) return;

    struct FLinearColor { float R, G, B, A; };
    FLinearColor col{r, g, b, 1.0f};

    for (int32_t i = 0; i < actors.Count; ++i) {
        UObject* actor = actors.Data[i];
        if (!mem::IsValidPtr(actor)) continue;

        std::string cls = ToLowerStr(actor->GetClassNameStr());
        if (cls.find("exponentialheightfog") != std::string::npos) {
            int32_t fcOff = FindPropertyOffset(actor->ClassPrivate, "Component");
            UObject* fc = (fcOff > 0) ? mem::Read<UObject*>(reinterpret_cast<uintptr_t>(actor) + fcOff) : nullptr;
            if (mem::IsValidPtr(fc)) {
                int32_t fogColOff = FindPropertyOffset(fc->ClassPrivate, "FogInscatteringColor");
                if (fogColOff > 0) {
                    *reinterpret_cast<FLinearColor*>(reinterpret_cast<uintptr_t>(fc) + fogColOff) = col;
                }
            }
        } else if (cls.find("sky") != std::string::npos) {
            for (const UStruct* s = actor->ClassPrivate; mem::IsValidPtr(s); s = s->SuperStruct) {
                for (FField* f = s->ChildProperties; mem::IsValidPtr(f); f = f->Next) {
                    std::string fn = ToLowerStr(GetNameByIndex(f->NamePrivate.ComparisonIndex));
                    if (fn.find("zenith") != std::string::npos || fn.find("horizon") != std::string::npos ||
                        fn.find("overall") != std::string::npos || fn.find("cloudcolor") != std::string::npos) {
                        auto prop = reinterpret_cast<const FProperty*>(f);
                        *reinterpret_cast<FLinearColor*>(reinterpret_cast<uintptr_t>(actor) + prop->Offset_Internal) = col;
                    }
                }
            }
        }
    }

    wasEnabled = enabled;
}

void UpdateBunnyHop(bool enabled, float speed) {
    if (!enabled) return;
    if ((GetAsyncKeyState(VK_SPACE) & 0x8000) == 0) return;

    UObject* world = GetWorld();
    if (!mem::IsValidPtr(world)) return;
    UObject* gi = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(world) + g_Offsets.World_OwningGameInstance);
    if (!mem::IsValidPtr(gi)) return;
    auto localPlayers = mem::Read<TArray<UObject*>>(reinterpret_cast<uintptr_t>(gi) + g_Offsets.GameInstance_LocalPlayers);
    if (localPlayers.Count <= 0 || !mem::IsValidPtr(localPlayers.Data)) return;
    UObject* lp = localPlayers.Data[0];
    if (!mem::IsValidPtr(lp)) return;
    UObject* pc = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(lp) + g_Offsets.Player_PlayerController);
    if (!mem::IsValidPtr(pc)) return;
    UObject* pawn = mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pc) + g_Offsets.PC_AcknowledgedPawn);
    if (!mem::IsValidPtr(pawn)) return;

    static int32_t cmcOff = -1;
    static int32_t modeOff = -1;
    static int32_t velOff = -1;
    if (cmcOff < 0) cmcOff = FindPropertyOffset(pawn->ClassPrivate, "CharacterMovement");
    UObject* cmc = (cmcOff > 0) ? mem::Read<UObject*>(reinterpret_cast<uintptr_t>(pawn) + cmcOff) : nullptr;
    if (!mem::IsValidPtr(cmc)) return;

    if (modeOff < 0) modeOff = FindPropertyOffset(cmc->ClassPrivate, "MovementMode");
    if (velOff < 0) velOff = FindPropertyOffset(cmc->ClassPrivate, "Velocity");
    if (modeOff < 0 || velOff < 0) return;

    uint8_t mode = mem::Read<uint8_t>(reinterpret_cast<uintptr_t>(cmc) + modeOff);
    if (mode == 1) { // MOVE_Walking
        static UObject* fnJump = nullptr;
        if (!mem::IsValidPtr(fnJump)) fnJump = FindFunctionInClass(pawn->ClassPrivate, "Jump");
        if (fnJump) {
            CallProcessEvent(pawn, fnJump, nullptr);
        }
    }

    FMinimalViewInfo pov{};
    if (!GetCameraPOV(pov)) return;

    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    float yaw = pov.Rotation.Yaw * kDegToRad;
    float fx = std::cos(yaw), fy = std::sin(yaw);
    float rx = -std::sin(yaw), ry = std::cos(yaw);

    float mx = 0.0f, my = 0.0f;
    if (GetAsyncKeyState('W') & 0x8000) { mx += fx; my += fy; }
    if (GetAsyncKeyState('S') & 0x8000) { mx -= fx; my -= fy; }
    if (GetAsyncKeyState('D') & 0x8000) { mx += rx; my += ry; }
    if (GetAsyncKeyState('A') & 0x8000) { mx -= rx; my -= ry; }

    float len = std::sqrt(mx * mx + my * my);
    if (len < 0.001f) {
        mx = fx; my = fy; len = 1.0f;
    }

    FVector vel = mem::Read<FVector>(reinterpret_cast<uintptr_t>(cmc) + velOff);
    vel.X = (mx / len) * speed;
    vel.Y = (my / len) * speed;
    *reinterpret_cast<FVector*>(reinterpret_cast<uintptr_t>(cmc) + velOff) = vel;
}

static void __fastcall HookedViewportProcessEvent(UObject* obj, UObject* func, void* params) {
    g_OrigViewportPE(obj, func, params);

    g_GameThreadId = GetCurrentThreadId();
    static ULONGLONG lastTickMs = 0;
    ULONGLONG now = GetTickCount64();
    if (now - lastTickMs < 8) return; // ~120Hz max on Game Thread
    float dt = static_cast<float>(std::min<ULONGLONG>(now - lastTickMs, 50)) / 1000.0f;
    lastTickMs = now;

    UpdateFreecam(g_Actions.freecam, g_Actions.freecamSpeed, dt, g_Actions.freecamTeleportOnExit);
    UpdateAirbrake(!g_Actions.freecam && g_Actions.airbrake, g_Actions.airbrakeSpeed, dt);
    UpdateFOV(g_Actions.fovChanger, g_Actions.customFov);
    UpdateThirdPerson(!g_Actions.freecam && g_Actions.thirdPerson);
    UpdateDisableSecurity(g_Actions.disableSecurity);
    UpdateGodmodeAndHeal(g_Actions.godmode, g_Actions.pendingHeal);
    UpdateWeaponMods(g_Actions.weaponMods);

    if (g_Actions.pendingApplyWeaponModel) {
        g_Actions.pendingApplyWeaponModel = false;
        g_Actions.lastWeaponModelResult = ApplyWeaponModel(g_Actions.pendingWeaponMeshName);
    }
}

void InstallGameThreadHook() {
    // No-op: actions run directly in Render() with render-safe guards.
}

void Shutdown() {
    if (g_ViewportVTable && g_OrigViewportPE) {
        DWORD oldProtect = 0;
        if (VirtualProtect(&g_ViewportVTable[0x44], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            g_ViewportVTable[0x44] = reinterpret_cast<void*>(g_OrigViewportPE);
            VirtualProtect(&g_ViewportVTable[0x44], sizeof(void*), oldProtect, &oldProtect);
        }
        g_ViewportVTable = nullptr;
        g_OrigViewportPE = nullptr;
    }
}

}
