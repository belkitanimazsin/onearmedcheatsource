#include "esp.hpp"
#include "ue4.hpp"
#include "memory.hpp"
#include "gxd_gui.hpp"
#include "imgui/imgui.h"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace esp {

enum class Category {
    None,
    Guard,
    Hostage,
    Camera,
    Loot,
};

struct Config {
    bool menuOpen = true;

    // Entity Filters
    bool showGuards = true;
    bool showHostages = true;
    bool showCameras = true;
    bool showLoot = true;
    bool showDebug = false;

    // ESP Features
    bool espBox = true;
    bool espSkeleton = true;
    bool espHealthBar = true;
    bool espWeaponName = true;
    bool espDistance = true;
    bool espSnaplines = false;

    // Chams & Skybox
    bool chamsCustomDepth = false;
    int chamsStencil = 1;
    bool weaponChams = false;
    bool weaponRgbChams = false;
    bool skyboxColor = false;
    bool skyboxRgb = false;
    float skyR = 0.35f, skyG = 0.55f, skyB = 1.0f;

    float maxDistanceMeters = 150.0f;
    float pullDistance = 140.0f;

    // Movement & Camera
    bool airbrake = false;
    float airbrakeSpeed = 1200.0f;
    bool freecam = false;
    bool freecamTeleportOnExit = true;
    float freecamSpeed = 1500.0f;
    bool fovChanger = false;
    float customFov = 110.0f;
    bool thirdPerson = false;
    bool disableSecurity = false;
    bool godmode = false;
    bool bunnyHop = false;
    float bhopSpeed = 1400.0f;
    bool watermark = true;

    // Aimbot / Combat
    bool aimbot = false;
    bool silentAim = false;
    bool wallShot = false;
    float wallShotDamage = 250.0f;
    int aimTargetType = 0; // 0 = Guards/Police, 1 = Hostages, 2 = All
    int aimBone = 0;       // 0 = Head, 1 = Chest
    int aimKey = 0;        // 0 = LAlt, 1 = LShift, 2 = Mouse5, 3 = RMB, 4 = Always
    float aimFov = 180.0f;
    float aimSmooth = 4.0f;
    bool showAimFov = true;
    bool autoshot = false;
    int aaMode = 0; // 0 = Off, 1 = Spinbot, 2 = Manual
    float aaSpinSpeed = 720.0f;
    float aaManualYaw = 180.0f;

    ue4::WeaponModSettings weaponMods{};
};

static Config g_Cfg{};
static char g_StatusMsg[128] = "Ready.";
static char g_CfgStatus[128] = "Config ready.";
static char g_CfgName[64] = "default";
static std::vector<std::string> g_CfgList;
static bool g_CfgInit = false;
static std::string g_WeaponSummary = "Click Refresh to inspect held weapons.";
static std::vector<std::string> g_WeaponMeshes;
static int g_SelectedMeshIdx = -1;
static char g_ModelStatus[128] = "Load a weapon mesh list to swap models.";

namespace fs = std::filesystem;

static fs::path GetConfigDir() {
    return fs::path("C:\\OAR_Configs");
}

static void RefreshConfigList() {
    g_CfgList.clear();
    std::error_code ec;
    fs::path dir = GetConfigDir();
    fs::create_directories(dir, ec);
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".cfg") {
            g_CfgList.push_back(entry.path().stem().string());
        }
    }
    std::sort(g_CfgList.begin(), g_CfgList.end());
}

static bool SaveConfig(const char* name) {
    if (!name || !name[0]) return false;
    std::error_code ec;
    fs::path dir = GetConfigDir();
    fs::create_directories(dir, ec);

    fs::path filePath = dir / (std::string(name) + ".cfg");
    std::ofstream out(filePath, std::ios::trunc);
    if (!out.is_open()) {
        std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Failed to save %s.cfg", name);
        return false;
    }

    out << "showGuards=" << g_Cfg.showGuards << "\n";
    out << "showHostages=" << g_Cfg.showHostages << "\n";
    out << "showCameras=" << g_Cfg.showCameras << "\n";
    out << "showLoot=" << g_Cfg.showLoot << "\n";
    out << "showDebug=" << g_Cfg.showDebug << "\n";
    out << "espBox=" << g_Cfg.espBox << "\n";
    out << "espSkeleton=" << g_Cfg.espSkeleton << "\n";
    out << "espHealthBar=" << g_Cfg.espHealthBar << "\n";
    out << "espWeaponName=" << g_Cfg.espWeaponName << "\n";
    out << "espDistance=" << g_Cfg.espDistance << "\n";
    out << "espSnaplines=" << g_Cfg.espSnaplines << "\n";
    out << "chamsCustomDepth=" << g_Cfg.chamsCustomDepth << "\n";
    out << "chamsStencil=" << g_Cfg.chamsStencil << "\n";
    out << "weaponChams=" << g_Cfg.weaponChams << "\n";
    out << "weaponRgbChams=" << g_Cfg.weaponRgbChams << "\n";
    out << "skyboxColor=" << g_Cfg.skyboxColor << "\n";
    out << "skyboxRgb=" << g_Cfg.skyboxRgb << "\n";
    out << "skyR=" << g_Cfg.skyR << "\n";
    out << "skyG=" << g_Cfg.skyG << "\n";
    out << "skyB=" << g_Cfg.skyB << "\n";
    out << "maxDistanceMeters=" << g_Cfg.maxDistanceMeters << "\n";
    out << "pullDistance=" << g_Cfg.pullDistance << "\n";
    out << "airbrake=" << g_Cfg.airbrake << "\n";
    out << "airbrakeSpeed=" << g_Cfg.airbrakeSpeed << "\n";
    out << "freecam=" << g_Cfg.freecam << "\n";
    out << "freecamTeleportOnExit=" << g_Cfg.freecamTeleportOnExit << "\n";
    out << "freecamSpeed=" << g_Cfg.freecamSpeed << "\n";
    out << "fovChanger=" << g_Cfg.fovChanger << "\n";
    out << "customFov=" << g_Cfg.customFov << "\n";
    out << "thirdPerson=" << g_Cfg.thirdPerson << "\n";
    out << "disableSecurity=" << g_Cfg.disableSecurity << "\n";
    out << "godmode=" << g_Cfg.godmode << "\n";
    out << "bunnyHop=" << g_Cfg.bunnyHop << "\n";
    out << "bhopSpeed=" << g_Cfg.bhopSpeed << "\n";
    out << "watermark=" << g_Cfg.watermark << "\n";
    out << "aimbot=" << g_Cfg.aimbot << "\n";
    out << "silentAim=" << g_Cfg.silentAim << "\n";
    out << "wallShot=" << g_Cfg.wallShot << "\n";
    out << "wallShotDamage=" << g_Cfg.wallShotDamage << "\n";
    out << "aimTargetType=" << g_Cfg.aimTargetType << "\n";
    out << "aimBone=" << g_Cfg.aimBone << "\n";
    out << "aimKey=" << g_Cfg.aimKey << "\n";
    out << "aimFov=" << g_Cfg.aimFov << "\n";
    out << "aimSmooth=" << g_Cfg.aimSmooth << "\n";
    out << "showAimFov=" << g_Cfg.showAimFov << "\n";
    out << "autoshot=" << g_Cfg.autoshot << "\n";
    out << "aaMode=" << g_Cfg.aaMode << "\n";
    out << "aaSpinSpeed=" << g_Cfg.aaSpinSpeed << "\n";
    out << "aaManualYaw=" << g_Cfg.aaManualYaw << "\n";
    out << "wepInfAmmo=" << g_Cfg.weaponMods.infiniteAmmo << "\n";
    out << "wepNoRecoil=" << g_Cfg.weaponMods.noRecoil << "\n";
    out << "wepNoSpread=" << g_Cfg.weaponMods.noSpread << "\n";
    out << "wepFullAuto=" << g_Cfg.weaponMods.fullAuto << "\n";
    out << "wepRapidFire=" << g_Cfg.weaponMods.rapidFire << "\n";
    out << "wepFireDelay=" << g_Cfg.weaponMods.fireDelay << "\n";
    out << "wepCustomDmg=" << g_Cfg.weaponMods.customDamage << "\n";
    out << "wepDmgVal=" << g_Cfg.weaponMods.damageValue << "\n";
    out << "darkTheme=" << gxd::g_Gui.darkTheme << "\n";
    out << "accentR=" << gxd::g_Gui.accentColor.x << "\n";
    out << "accentG=" << gxd::g_Gui.accentColor.y << "\n";
    out << "accentB=" << gxd::g_Gui.accentColor.z << "\n";
    out.close();

    RefreshConfigList();
    std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Saved %s.cfg", name);
    return true;
}

static bool LoadConfig(const char* name) {
    if (!name || !name[0]) return false;
    fs::path filePath = GetConfigDir() / (std::string(name) + ".cfg");
    std::ifstream in(filePath);
    if (!in.is_open()) {
        std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Not found: %s.cfg", name);
        return false;
    }

    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);

        auto toBool = [&]() { return std::stoi(v) != 0; };
        auto toInt = [&]() { return std::stoi(v); };
        auto toFloat = [&]() { return std::stof(v); };

        try {
            if (k == "showGuards") g_Cfg.showGuards = toBool();
            else if (k == "showHostages") g_Cfg.showHostages = toBool();
            else if (k == "showCameras") g_Cfg.showCameras = toBool();
            else if (k == "showLoot") g_Cfg.showLoot = toBool();
            else if (k == "showDebug") g_Cfg.showDebug = toBool();
            else if (k == "espBox") g_Cfg.espBox = toBool();
            else if (k == "espSkeleton") g_Cfg.espSkeleton = toBool();
            else if (k == "espHealthBar") g_Cfg.espHealthBar = toBool();
            else if (k == "espWeaponName") g_Cfg.espWeaponName = toBool();
            else if (k == "espDistance") g_Cfg.espDistance = toBool();
            else if (k == "espSnaplines") g_Cfg.espSnaplines = toBool();
            else if (k == "chamsCustomDepth") g_Cfg.chamsCustomDepth = toBool();
            else if (k == "chamsStencil") g_Cfg.chamsStencil = toInt();
            else if (k == "weaponChams") g_Cfg.weaponChams = toBool();
            else if (k == "weaponRgbChams") g_Cfg.weaponRgbChams = toBool();
            else if (k == "skyboxColor") g_Cfg.skyboxColor = toBool();
            else if (k == "skyboxRgb") g_Cfg.skyboxRgb = toBool();
            else if (k == "skyR") g_Cfg.skyR = toFloat();
            else if (k == "skyG") g_Cfg.skyG = toFloat();
            else if (k == "skyB") g_Cfg.skyB = toFloat();
            else if (k == "maxDistanceMeters") g_Cfg.maxDistanceMeters = toFloat();
            else if (k == "pullDistance") g_Cfg.pullDistance = toFloat();
            else if (k == "airbrake") g_Cfg.airbrake = toBool();
            else if (k == "airbrakeSpeed") g_Cfg.airbrakeSpeed = toFloat();
            else if (k == "freecam") g_Cfg.freecam = toBool();
            else if (k == "freecamTeleportOnExit") g_Cfg.freecamTeleportOnExit = toBool();
            else if (k == "freecamSpeed") g_Cfg.freecamSpeed = toFloat();
            else if (k == "fovChanger") g_Cfg.fovChanger = toBool();
            else if (k == "customFov") g_Cfg.customFov = toFloat();
            else if (k == "thirdPerson") g_Cfg.thirdPerson = toBool();
            else if (k == "disableSecurity") g_Cfg.disableSecurity = toBool();
            else if (k == "godmode") g_Cfg.godmode = toBool();
            else if (k == "bunnyHop") g_Cfg.bunnyHop = toBool();
            else if (k == "bhopSpeed") g_Cfg.bhopSpeed = toFloat();
            else if (k == "watermark") g_Cfg.watermark = toBool();
            else if (k == "aimbot") g_Cfg.aimbot = toBool();
            else if (k == "silentAim") g_Cfg.silentAim = toBool();
            else if (k == "wallShot") g_Cfg.wallShot = toBool();
            else if (k == "wallShotDamage") g_Cfg.wallShotDamage = toFloat();
            else if (k == "aimTargetType") g_Cfg.aimTargetType = toInt();
            else if (k == "aimBone") g_Cfg.aimBone = toInt();
            else if (k == "aimKey") g_Cfg.aimKey = toInt();
            else if (k == "aimFov") g_Cfg.aimFov = toFloat();
            else if (k == "aimSmooth") g_Cfg.aimSmooth = toFloat();
            else if (k == "showAimFov") g_Cfg.showAimFov = toBool();
            else if (k == "autoshot") g_Cfg.autoshot = toBool();
            else if (k == "aaMode") g_Cfg.aaMode = toInt();
            else if (k == "aaSpinSpeed") g_Cfg.aaSpinSpeed = toFloat();
            else if (k == "aaManualYaw") g_Cfg.aaManualYaw = toFloat();
            else if (k == "wepInfAmmo") g_Cfg.weaponMods.infiniteAmmo = toBool();
            else if (k == "wepNoRecoil") g_Cfg.weaponMods.noRecoil = toBool();
            else if (k == "wepNoSpread") g_Cfg.weaponMods.noSpread = toBool();
            else if (k == "wepFullAuto") g_Cfg.weaponMods.fullAuto = toBool();
            else if (k == "wepRapidFire") g_Cfg.weaponMods.rapidFire = toBool();
            else if (k == "wepFireDelay") g_Cfg.weaponMods.fireDelay = toFloat();
            else if (k == "wepCustomDmg") g_Cfg.weaponMods.customDamage = toBool();
            else if (k == "wepDmgVal") g_Cfg.weaponMods.damageValue = toFloat();
            else if (k == "darkTheme") gxd::g_Gui.darkTheme = toBool();
            else if (k == "accentR") gxd::g_Gui.accentColor.x = toFloat();
            else if (k == "accentG") gxd::g_Gui.accentColor.y = toFloat();
            else if (k == "accentB") gxd::g_Gui.accentColor.z = toFloat();
        } catch (...) {
        }
    }

    std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Loaded %s.cfg", name);
    return true;
}

static void DeleteConfig(const char* name) {
    if (!name || !name[0]) return;
    std::error_code ec;
    fs::path filePath = GetConfigDir() / (std::string(name) + ".cfg");
    if (fs::remove(filePath, ec)) {
        RefreshConfigList();
        std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Deleted %s.cfg", name);
    } else {
        std::snprintf(g_CfgStatus, sizeof(g_CfgStatus), "Could not delete %s.cfg", name);
    }
}

bool IsMenuOpen() {
    return g_Cfg.menuOpen;
}

void ToggleMenu() {
    g_Cfg.menuOpen = !g_Cfg.menuOpen;
}

static std::string ToLower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

static bool ContainsAny(const std::string& haystack, std::initializer_list<const char*> needles) {
    for (const char* n : needles) {
        if (haystack.find(n) != std::string::npos) return true;
    }
    return false;
}

static bool IsMoneyClass(const std::string& lowerClass) {
    if (ContainsAny(lowerClass, {"fx_", "icon_", "charm_", "skin_", "particle"})) return false;
    return ContainsAny(lowerClass, {"money_", "cash"});
}

static Category ClassifyActor(const std::string& lowerClass, std::string& outLabel) {
    if (ContainsAny(lowerClass, {"fx_", "icon_", "charm_", "skin_", "particle", "fardistance", "spawner", "manager", "patrolpoint", "spot", "scanpoint", "escortpoint"})) {
        return Category::None;
    }

    if (ContainsAny(lowerClass, {"npc_guard", "halloweenguard", "security_guard", "npc_police", "ghoulpolice", "npc_interceptor", "powerboxdefuser", "swat"})) {
        if (lowerClass.find("swat") != std::string::npos) outLabel = "SWAT";
        else if (lowerClass.find("juggernaut") != std::string::npos) outLabel = "Juggernaut";
        else if (lowerClass.find("shield") != std::string::npos) outLabel = "Shield";
        else if (lowerClass.find("police") != std::string::npos) outLabel = "Police";
        else outLabel = "Guard";
        return Category::Guard;
    }

    if (ContainsAny(lowerClass, {"civilian_npc", "npc_civilian", "hostage"})) {
        outLabel = "Hostage";
        return Category::Hostage;
    }

    if (ContainsAny(lowerClass, {"camerabp", "bp_prop_camera", "securitycam"}) &&
        !ContainsAny(lowerClass, {"cameramanager", "camerablinder", "cameraui", "camerashake", "spectator"})) {
        outLabel = "Camera";
        return Category::Camera;
    }

    if (ContainsAny(lowerClass, {"money_", "cash", "goldbar", "goldpile", "goldwatch", "golden", "jewel", "diamond", "duffelbag", "safedepositbox", "loot"})) {
        if (lowerClass.find("gold") != std::string::npos) outLabel = "Gold";
        else if (ContainsAny(lowerClass, {"jewel", "diamond"})) outLabel = "Jewel";
        else if (lowerClass.find("duffelbag") != std::string::npos) outLabel = "Bag";
        else if (lowerClass.find("safedeposit") != std::string::npos) outLabel = "SafeBox";
        else outLabel = "Money";
        return Category::Loot;
    }

    return Category::None;
}

static bool IsNoisyEngineClass(const std::string& lowerClass) {
    return ContainsAny(lowerClass, {
        "staticmeshactor", "pointlight", "spotlight", "rectlight", "directionallight",
        "decalactor", "volume", "navmesh", "playerstart", "sky", "fog", "reflection",
        "atmospheric", "brush", "landscape", "foliage", "spline", "emitter",
        "playercameramanager", "playercontroller", "gamemode", "gamestate", "playerstate",
        "hud", "worldsettings", "levelsequence", "ambient", "audio", "sound"
    });
}

static void PullLootToPlayer(bool moneyOnly) {
    ue4::FVector targetBase{};
    if (!ue4::GetPlayerSpawnTarget(g_Cfg.pullDistance, targetBase)) {
        std::snprintf(g_StatusMsg, sizeof(g_StatusMsg), "Not in-game yet.");
        return;
    }

    ue4::UObject* world = ue4::GetWorld();
    if (!mem::IsValidPtr(world)) return;

    const auto& offs = ue4::GetOffsets();
    ue4::UObject* level = mem::Read<ue4::UObject*>(reinterpret_cast<uintptr_t>(world) + offs.World_PersistentLevel);
    if (!mem::IsValidPtr(level)) return;

    auto actors = mem::Read<ue4::TArray<ue4::UObject*>>(reinterpret_cast<uintptr_t>(level) + offs.Level_Actors);
    if (actors.Count <= 0 || actors.Count > 20000 || !mem::IsValidPtr(actors.Data)) return;

    int pulled = 0;
    for (int32_t i = 0; i < actors.Count; ++i) {
        ue4::UObject* actor = actors.Data[i];
        if (!mem::IsValidPtr(actor)) continue;

        std::string lowerCls = ToLower(actor->GetClassNameStr());
        if (lowerCls.empty()) continue;

        bool match = false;
        if (moneyOnly) {
            match = IsMoneyClass(lowerCls);
        } else {
            std::string dummy;
            match = (ClassifyActor(lowerCls, dummy) == Category::Loot) &&
                    lowerCls.find("safedeposit") == std::string::npos;
        }

        if (!match) continue;

        float angle = static_cast<float>(pulled) * 0.65f;
        float radius = 15.0f + static_cast<float>(pulled % 5) * 10.0f;
        ue4::FVector dest{
            targetBase.X + std::cos(angle) * radius,
            targetBase.Y + std::sin(angle) * radius,
            targetBase.Z + static_cast<float>((pulled % 3) * 12)
        };

        if (ue4::SetActorLocation(actor, dest)) {
            ++pulled;
        }
    }

    std::snprintf(g_StatusMsg, sizeof(g_StatusMsg), "Pulled %d %s items to you.", pulled, moneyOnly ? "money" : "loot");
}

static void DrawShadowText(ImDrawList* draw, ImVec2 pos, ImU32 col, const char* text) {
    draw->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 220), text);
    draw->AddText(pos, col, text);
}

static void DrawWatermark(ImDrawList* draw, float screenW) {
    if (!g_Cfg.watermark) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    int fps = static_cast<int>(ImGui::GetIO().Framerate + 0.5f);

    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "GXD | OAR | %d FPS | %02d:%02d:%02d",
        fps, st.wHour, st.wMinute, st.wSecond);

    ImVec2 ts = ImGui::CalcTextSize(buf);
    float padX = 10.0f;
    float padY = 6.0f;
    float boxW = ts.x + padX * 2.0f;
    float boxH = ts.y + padY * 2.0f;
    float x = screenW - boxW - 14.0f;
    float y = 14.0f;

    ImU32 bg = gxd::g_Gui.darkTheme ? IM_COL32(18, 20, 26, 220) : IM_COL32(242, 243, 246, 230);
    ImU32 border = IM_COL32(255, 255, 255, 25);
    ImU32 accent = ImGui::GetColorU32(gxd::g_Gui.accentColor);
    ImU32 textCol = gxd::g_Gui.darkTheme ? IM_COL32(240, 242, 248, 255) : IM_COL32(20, 22, 26, 255);

    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + boxW, y + boxH), bg, 4.0f);
    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + boxW, y + 2.0f), accent, 4.0f, ImDrawFlags_RoundCornersTop);
    draw->AddRect(ImVec2(x, y), ImVec2(x + boxW, y + boxH), border, 4.0f);
    draw->AddText(ImVec2(x + padX, y + padY + 1.0f), textCol, buf);
}

static void DrawFreecamCrosshair(ImDrawList* draw, float screenW, float screenH) {
    float cx = screenW * 0.5f;
    float cy = screenH * 0.5f;
    ImU32 col = ImGui::GetColorU32(gxd::g_Gui.accentColor);
    ImU32 outline = IM_COL32(0, 0, 0, 210);

    // Crisp tactical diamond + split crosshair
    float gap = 5.0f;
    float len = 13.0f;
    draw->AddLine(ImVec2(cx - len, cy), ImVec2(cx - gap, cy), outline, 3.0f);
    draw->AddLine(ImVec2(cx + gap, cy), ImVec2(cx + len, cy), outline, 3.0f);
    draw->AddLine(ImVec2(cx, cy - len), ImVec2(cx, cy - gap), outline, 3.0f);
    draw->AddLine(ImVec2(cx, cy + gap), ImVec2(cx, cy + len), outline, 3.0f);

    draw->AddLine(ImVec2(cx - len, cy), ImVec2(cx - gap, cy), col, 1.5f);
    draw->AddLine(ImVec2(cx + gap, cy), ImVec2(cx + len, cy), col, 1.5f);
    draw->AddLine(ImVec2(cx, cy - len), ImVec2(cx, cy - gap), col, 1.5f);
    draw->AddLine(ImVec2(cx, cy + gap), ImVec2(cx, cy + len), col, 1.5f);
    draw->AddCircleFilled(ImVec2(cx, cy), 2.2f, col);

    const char* hint = "FREECAM | LMB: Teleport";
    ImVec2 ts = ImGui::CalcTextSize(hint);
    DrawShadowText(draw, ImVec2(cx - ts.x * 0.5f, cy + len + 6.0f), col, hint);
}

static float NormalizeAngle(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

static ue4::FRotator CalcAngle(const ue4::FVector& src, const ue4::FVector& dst) {
    float dx = dst.X - src.X;
    float dy = dst.Y - src.Y;
    float dz = dst.Z - src.Z;
    float hyp = std::sqrt(dx * dx + dy * dy);
    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
    ue4::FRotator rot{};
    rot.Pitch = std::atan2(dz, hyp) * kRadToDeg;
    rot.Yaw = std::atan2(dy, dx) * kRadToDeg;
    rot.Roll = 0.0f;
    return rot;
}

void Render(float screenW, float screenH) {
    if (!g_CfgInit) {
        g_CfgInit = true;
        RefreshConfigList();
        if (fs::exists(GetConfigDir() / "default.cfg")) {
            LoadConfig("default");
        }
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;

    auto& act = ue4::GetGameThreadActions();
    ue4::UpdateFreecam(g_Cfg.freecam, g_Cfg.freecamSpeed, dt, g_Cfg.freecamTeleportOnExit);
    ue4::UpdateAirbrake(!g_Cfg.freecam && g_Cfg.airbrake, g_Cfg.airbrakeSpeed, dt);
    ue4::UpdateBunnyHop(!g_Cfg.freecam && !g_Cfg.airbrake && g_Cfg.bunnyHop, g_Cfg.bhopSpeed);
    ue4::UpdateFOV(g_Cfg.fovChanger, g_Cfg.customFov);
    ue4::UpdateThirdPerson(!g_Cfg.freecam && g_Cfg.thirdPerson);
    ue4::UpdateDisableSecurity(g_Cfg.disableSecurity);
    ue4::UpdateGodmodeAndHeal(g_Cfg.godmode, act.pendingHeal);
    float timeSec = static_cast<float>(ImGui::GetTime());
    ue4::UpdateAntiAim(g_Cfg.aaMode, g_Cfg.aaSpinSpeed, g_Cfg.aaManualYaw, dt);
    ue4::UpdateWeaponChams(g_Cfg.weaponChams, g_Cfg.weaponRgbChams, timeSec);
    ue4::UpdateSkyboxColor(g_Cfg.skyboxColor, g_Cfg.skyboxRgb, g_Cfg.skyR, g_Cfg.skyG, g_Cfg.skyB, timeSec);
    ue4::UpdateWeaponMods(g_Cfg.weaponMods);

    if (act.pendingApplyWeaponModel) {
        act.pendingApplyWeaponModel = false;
        act.lastWeaponModelResult = ue4::ApplyWeaponModel(act.pendingWeaponMeshName);
    }

    static bool silentRestorePending = false;
    static ue4::FRotator silentSavedRot{};
    if (silentRestorePending) {
        ue4::SetControlRotation(silentSavedRot);
        silentRestorePending = false;
    }

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    DrawWatermark(draw, screenW);
    if (!g_Cfg.menuOpen) {
        DrawShadowText(draw, ImVec2(14.0f, 12.0f), IM_COL32(220, 225, 235, 210), "GXD OAR [INSERT]");
    }

    if ((g_Cfg.aimbot || g_Cfg.silentAim || g_Cfg.wallShot || g_Cfg.autoshot) && g_Cfg.showAimFov) {
        draw->AddCircle(ImVec2(screenW * 0.5f, screenH * 0.5f), g_Cfg.aimFov, IM_COL32(255, 255, 255, 110), 64, 1.2f);
    }

    ue4::FMinimalViewInfo pov{};
    if (!ue4::GetCameraPOV(pov)) return;

    ue4::UObject* world = ue4::GetWorld();
    if (!mem::IsValidPtr(world)) return;

    const auto& offs = ue4::GetOffsets();
    ue4::UObject* level = mem::Read<ue4::UObject*>(reinterpret_cast<uintptr_t>(world) + offs.World_PersistentLevel);
    if (!mem::IsValidPtr(level)) return;

    auto actors = mem::Read<ue4::TArray<ue4::UObject*>>(reinterpret_cast<uintptr_t>(level) + offs.Level_Actors);
    if (actors.Count <= 0 || actors.Count > 20000 || !mem::IsValidPtr(actors.Data)) return;

    std::vector<std::pair<ue4::FVector, ue4::FVector>> boneSegs;

    ue4::UObject* bestTarget = nullptr;
    ue4::FVector bestTargetPos{};
    float bestFovDist = g_Cfg.aimFov;

    for (int32_t i = 0; i < actors.Count; ++i) {
        ue4::UObject* actor = actors.Data[i];
        if (!mem::IsValidPtr(actor)) continue;

        ue4::FVector loc{};
        if (!ue4::GetActorLocation(actor, loc)) continue;

        float dist = loc.DistanceMeters(pov.Location);
        if (dist < 1.0f || dist > g_Cfg.maxDistanceMeters) continue;

        std::string clsName = actor->GetClassNameStr();
        if (clsName.empty()) continue;

        std::string lowerCls = ToLower(clsName);
        std::string label;
        Category cat = ClassifyActor(lowerCls, label);

        if (cat == Category::None) {
            if (g_Cfg.showDebug && dist <= 25.0f && !IsNoisyEngineClass(lowerCls)) {
                ue4::FVector2D scr{};
                if (ue4::WorldToScreen(loc, pov, screenW, screenH, scr)) {
                    char buf[96]{};
                    std::snprintf(buf, sizeof(buf), "%s [%.0fm]", clsName.c_str(), dist);
                    DrawShadowText(draw, ImVec2(scr.X, scr.Y), IM_COL32(220, 220, 220, 220), buf);
                }
            }
            continue;
        }

        ImU32 col = IM_COL32(255, 255, 255, 255);
        bool isHumanoid = false;

        switch (cat) {
            case Category::Guard:
                if (!g_Cfg.showGuards) continue;
                col = IM_COL32(255, 72, 72, 245);
                isHumanoid = true;
                break;
            case Category::Hostage:
                if (!g_Cfg.showHostages) continue;
                col = IM_COL32(64, 215, 255, 245);
                isHumanoid = true;
                break;
            case Category::Camera:
                if (!g_Cfg.showCameras) continue;
                col = IM_COL32(255, 215, 50, 245);
                break;
            case Category::Loot:
                if (!g_Cfg.showLoot) continue;
                col = IM_COL32(75, 255, 115, 245);
                break;
            default:
                continue;
        }

        char headerBuf[96]{};
        if (g_Cfg.espDistance) {
            std::snprintf(headerBuf, sizeof(headerBuf), "%s [%.0fm]", label.c_str(), dist);
        } else {
            std::snprintf(headerBuf, sizeof(headerBuf), "%s", label.c_str());
        }

        if (isHumanoid) {
            float hp = 100.0f, maxHp = 100.0f;
            bool hasHp = ue4::GetActorHealth(actor, hp, maxHp);

            // Aimbot target selection (skip dead targets)
            bool isAlive = !hasHp || hp > 0.5f;
            bool validTarget = isAlive && (
                               (g_Cfg.aimTargetType == 2) ||
                               (g_Cfg.aimTargetType == 0 && cat == Category::Guard) ||
                               (g_Cfg.aimTargetType == 1 && cat == Category::Hostage));
            if (validTarget && (g_Cfg.aimbot || g_Cfg.silentAim || g_Cfg.wallShot || g_Cfg.autoshot)) {
                ue4::FVector aimWorld{};
                if (!ue4::GetActorBonePosition(actor, g_Cfg.aimBone == 0, aimWorld)) {
                    aimWorld = ue4::FVector{loc.X, loc.Y, loc.Z + (g_Cfg.aimBone == 0 ? 64.0f : 24.0f)};
                }
                ue4::FVector2D aimScr{};
                if (ue4::WorldToScreen(aimWorld, pov, screenW, screenH, aimScr)) {
                    float dx = aimScr.X - screenW * 0.5f;
                    float dy = aimScr.Y - screenH * 0.5f;
                    float fovDist = std::sqrt(dx * dx + dy * dy);
                    if (fovDist < bestFovDist) {
                        bestFovDist = fovDist;
                        bestTarget = actor;
                        bestTargetPos = aimWorld;
                    }
                }
            }

            ue4::UObject* mesh = ue4::GetActorMesh(actor);
            static bool prevChams = false;
            if (mesh && (g_Cfg.chamsCustomDepth || prevChams)) {
                ue4::ApplyMeshChams(mesh, g_Cfg.chamsCustomDepth, g_Cfg.chamsStencil);
            }
            if (i == actors.Count - 1) {
                prevChams = g_Cfg.chamsCustomDepth;
            }

            ue4::FVector headWorld{loc.X, loc.Y, loc.Z + 88.0f};
            ue4::FVector feetWorld{loc.X, loc.Y, loc.Z - 88.0f};
            ue4::FVector2D headScr{}, feetScr{};
            if (!ue4::WorldToScreen(headWorld, pov, screenW, screenH, headScr)) continue;
            if (!ue4::WorldToScreen(feetWorld, pov, screenW, screenH, feetScr)) continue;

            float boxH = std::max(12.0f, feetScr.Y - headScr.Y);
            float boxW = boxH * 0.52f;
            float bx = headScr.X - boxW * 0.5f;
            float by = headScr.Y;

            if (g_Cfg.espBox) {
                draw->AddRect(ImVec2(bx - 1.0f, by - 1.0f), ImVec2(bx + boxW + 1.0f, by + boxH + 1.0f), IM_COL32(0, 0, 0, 190));
                draw->AddRect(ImVec2(bx, by), ImVec2(bx + boxW, by + boxH), col, 0.0f, 0, 1.5f);
            }

            if (g_Cfg.espSkeleton && mesh && ue4::GetMeshSkeletonSegments(mesh, boneSegs)) {
                ImU32 skelCol = (cat == Category::Guard) ? IM_COL32(255, 190, 90, 235) : IM_COL32(140, 235, 255, 235);
                for (const auto& [p1, p2] : boneSegs) {
                    ue4::FVector2D s1{}, s2{};
                    if (ue4::WorldToScreen(p1, pov, screenW, screenH, s1) &&
                        ue4::WorldToScreen(p2, pov, screenW, screenH, s2)) {
                        draw->AddLine(ImVec2(s1.X, s1.Y), ImVec2(s2.X, s2.Y), skelCol, 1.3f);
                    }
                }
            }

            if (g_Cfg.espHealthBar && hasHp) {
                float ratio = std::clamp(hp / maxHp, 0.0f, 1.0f);
                float barX = bx - 6.0f;
                float fillH = boxH * ratio;
                draw->AddRectFilled(ImVec2(barX - 1.0f, by - 1.0f), ImVec2(barX + 4.0f, by + boxH + 1.0f), IM_COL32(0, 0, 0, 200));
                ImU32 hpCol = IM_COL32(
                    static_cast<int>((1.0f - ratio) * 255.0f),
                    static_cast<int>(ratio * 255.0f),
                    40, 245);
                draw->AddRectFilled(ImVec2(barX, by + boxH - fillH), ImVec2(barX + 3.0f, by + boxH), hpCol);
            }

            DrawShadowText(draw, ImVec2(bx, by - 15.0f), col, headerBuf);

            if (g_Cfg.espWeaponName) {
                std::string wep = ue4::GetActorWeaponName(actor);
                if (!wep.empty()) {
                    DrawShadowText(draw, ImVec2(bx, by + boxH + 2.0f), IM_COL32(255, 230, 140, 240), wep.c_str());
                }
            }

            if (g_Cfg.espSnaplines) {
                draw->AddLine(ImVec2(screenW * 0.5f, screenH), ImVec2(bx + boxW * 0.5f, by + boxH), col, 1.0f);
            }
        } else {
            ue4::FVector2D scr{};
            if (!ue4::WorldToScreen(loc, pov, screenW, screenH, scr)) continue;

            if (g_Cfg.espBox) {
                draw->AddRect(ImVec2(scr.X - 4.0f, scr.Y - 4.0f), ImVec2(scr.X + 4.0f, scr.Y + 4.0f), col, 1.0f, 0, 1.5f);
            }
            DrawShadowText(draw, ImVec2(scr.X + 7.0f, scr.Y - 7.0f), col, headerBuf);
        }
    }

    // Apply Aimbot / Silent Aim / Wall Shot
    if (bestTarget && !g_Cfg.menuOpen) {
        static bool prevLmb = false;
        static bool ignoreNextLmb = false;
        bool lmbDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool lmbPressed = lmbDown && !prevLmb;
        prevLmb = lmbDown;

        if (ignoreNextLmb && lmbPressed) {
            lmbPressed = false;
            ignoreNextLmb = false;
        }

        bool aimKeyHeld = (g_Cfg.aimKey == 4) ||
                          (g_Cfg.aimKey == 0 && (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0) ||
                          (g_Cfg.aimKey == 1 && (GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0) ||
                          (g_Cfg.aimKey == 2 && (GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0) ||
                          (g_Cfg.aimKey == 3 && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);

        ue4::FRotator targetRot = CalcAngle(pov.Location, bestTargetPos);

        if (g_Cfg.aimbot && aimKeyHeld) {
            ue4::FRotator curRot{};
            if (ue4::GetControlRotation(curRot)) {
                float dPitch = NormalizeAngle(targetRot.Pitch - curRot.Pitch);
                float dYaw = NormalizeAngle(targetRot.Yaw - curRot.Yaw);
                float smooth = std::max(1.0f, g_Cfg.aimSmooth);
                ue4::FRotator nextRot{
                    curRot.Pitch + dPitch / smooth,
                    curRot.Yaw + dYaw / smooth,
                    0.0f
                };
                ue4::SetControlRotation(nextRot);
            }
        }

        if (lmbPressed || (g_Cfg.autoshot && !lmbDown)) {
            bool canFire = true;
            if (g_Cfg.autoshot && !lmbPressed) {
                static ULONGLONG lastAutoMs = 0;
                ULONGLONG now = GetTickCount64();
                if (now - lastAutoMs < 180) {
                    canFire = false;
                } else {
                    lastAutoMs = now;
                    if (!g_Cfg.wallShot && !ue4::IsTargetVisible(pov.Location, bestTargetPos, bestTarget)) {
                        canFire = false;
                    }
                }
            }

            if (canFire) {
                if (g_Cfg.silentAim && ue4::GetControlRotation(silentSavedRot)) {
                    ue4::SetControlRotation(targetRot);
                    silentRestorePending = true;
                }

                // Only simulate physical mouse click if Wall Shot is OFF (avoids wall-impact particle spam)
                if (g_Cfg.autoshot && !lmbPressed && !g_Cfg.wallShot) {
                    ignoreNextLmb = true;
                    INPUT inp[2]{};
                    inp[0].type = INPUT_MOUSE;
                    inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                    inp[1].type = INPUT_MOUSE;
                    inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                    SendInput(2, inp, sizeof(INPUT));
                }

                if (g_Cfg.wallShot) {
                    static ULONGLONG lastWallShotMs = 0;
                    ULONGLONG now = GetTickCount64();
                    if (now - lastWallShotMs >= 180) {
                        lastWallShotMs = now;
                        ue4::ApplyPointWallDamage(bestTarget, g_Cfg.wallShotDamage);
                    }
                } else if (g_Cfg.silentAim) {
                    static ULONGLONG lastSilentHitMs = 0;
                    ULONGLONG now = GetTickCount64();
                    if (now - lastSilentHitMs >= 180) {
                        lastSilentHitMs = now;
                        ue4::ApplyPointWallDamage(bestTarget, g_Cfg.weaponMods.customDamage ? g_Cfg.weaponMods.damageValue : 100.0f);
                    }
                }
            }
        }
    }
}

void RenderMenu() {
    gxd::g_Gui.ApplyStyle();

    ImGui::SetNextWindowSize(ImVec2(740.0f, 520.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("GXD_OAR_Menu", &g_Cfg.menuOpen, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground)) {
        ImGui::End();
        return;
    }

    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImDrawList* draw = win->DrawList;
    ImVec2 pos = win->Pos;
    ImVec2 size = win->Size;

    ImU32 mainBg = gxd::g_Gui.darkTheme ? IM_COL32(20, 20, 23, 252) : IM_COL32(246, 246, 248, 252);
    ImU32 sideBg = gxd::g_Gui.darkTheme ? IM_COL32(26, 26, 30, 255) : IM_COL32(236, 236, 240, 255);
    ImU32 cardBg = gxd::g_Gui.darkTheme ? IM_COL32(30, 30, 34, 255) : IM_COL32(240, 240, 242, 255);
    ImU32 borderCol = gxd::g_Gui.darkTheme ? IM_COL32(45, 45, 52, 255) : IM_COL32(205, 205, 212, 255);
    ImU32 titleCol = gxd::g_Gui.darkTheme ? IM_COL32(245, 246, 250, 255) : IM_COL32(20, 22, 26, 255);

    // Main GXD rounded shell + left sidebar panel
    draw->AddRectFilled(pos, pos + size, mainBg, 8.0f);
    draw->AddRectFilled(pos, ImVec2(pos.x + 170.0f, pos.y + size.y), sideBg, 8.0f, ImDrawFlags_RoundCornersLeft);
    draw->AddRect(pos, pos + size, borderCol, 8.0f);
    draw->AddLine(ImVec2(pos.x + 170.0f, pos.y), ImVec2(pos.x + 170.0f, pos.y + size.y), borderCol);

    // GXD CHEATS v3.0 header in sidebar
    draw->AddText(ImVec2(pos.x + 26.0f, pos.y + 20.0f), titleCol, "GXD CHEATS");
    draw->AddText(ImVec2(pos.x + 114.0f, pos.y + 20.0f), ImGui::GetColorU32(gxd::g_Gui.accentColor), "v3.0");

    // Bottom status card (like GXD user card)
    ImVec2 footMin(pos.x + 8.0f, pos.y + size.y - 54.0f);
    ImVec2 footMax(pos.x + 162.0f, pos.y + size.y - 8.0f);
    draw->AddRectFilled(footMin, footMax, cardBg, 6.0f);
    draw->AddRect(footMin, footMax, borderCol, 6.0f);
    draw->AddText(ImVec2(footMin.x + 10.0f, footMin.y + 7.0f), titleCol, "One-Armed Robber");
    draw->AddText(ImVec2(footMin.x + 10.0f, footMin.y + 24.0f), ImGui::GetColorU32(gxd::g_Gui.accentColor), "INS: Menu | END: Exit");

    // Sidebar tabs
    ImGui::SetCursorPos(ImVec2(5.0f, 64.0f));
    ImGui::BeginChild("##gxd_tabs", ImVec2(160.0f, size.y - 126.0f), false, ImGuiWindowFlags_NoBackground);
    {
        gxd::g_Gui.GroupTitle("Combat");
        if (gxd::g_Gui.Tab("[A]", "Aimbot", gxd::g_Gui.tabIndex == 4)) {
            gxd::g_Gui.tabIndex = 4;
            gxd::g_Gui.subtabIndex = 0;
        }

        ImGui::Spacing();
        gxd::g_Gui.GroupTitle("Visuals");
        if (gxd::g_Gui.Tab("[V]", "ESP & Chams", gxd::g_Gui.tabIndex == 0)) {
            gxd::g_Gui.tabIndex = 0;
            gxd::g_Gui.subtabIndex = 0;
        }

        ImGui::Spacing();
        gxd::g_Gui.GroupTitle("World & Loot");
        if (gxd::g_Gui.Tab("[M]", "Money & Loot", gxd::g_Gui.tabIndex == 1)) {
            gxd::g_Gui.tabIndex = 1;
            gxd::g_Gui.subtabIndex = 0;
        }
        if (gxd::g_Gui.Tab("[W]", "Weapons", gxd::g_Gui.tabIndex == 3)) {
            gxd::g_Gui.tabIndex = 3;
            gxd::g_Gui.subtabIndex = 0;
        }

        ImGui::Spacing();
        gxd::g_Gui.GroupTitle("System");
        if (gxd::g_Gui.Tab("[S]", "Settings", gxd::g_Gui.tabIndex == 2)) {
            gxd::g_Gui.tabIndex = 2;
            gxd::g_Gui.subtabIndex = 0;
        }
    }
    ImGui::EndChild();

    // Right content area
    ImGui::SetCursorPos(ImVec2(184.0f, 18.0f));
    ImGui::BeginChild("##gxd_content", ImVec2(size.x - 198.0f, size.y - 32.0f), false, ImGuiWindowFlags_NoBackground);
    {
        float cw = ImGui::GetWindowWidth();
        float halfW = (cw - 12.0f) * 0.5f;

        if (gxd::g_Gui.tabIndex == 0) {
            ImGui::BeginChild("##subtabs", ImVec2(320.0f, 28.0f), false, ImGuiWindowFlags_NoBackground);
            if (gxd::g_Gui.Subtab("Filters", gxd::g_Gui.subtabIndex == 0, 3)) gxd::g_Gui.subtabIndex = 0;
            ImGui::SameLine(0, 0);
            if (gxd::g_Gui.Subtab("ESP Options", gxd::g_Gui.subtabIndex == 1, 3)) gxd::g_Gui.subtabIndex = 1;
            ImGui::SameLine(0, 0);
            if (gxd::g_Gui.Subtab("Chams & Sky", gxd::g_Gui.subtabIndex == 2, 3)) gxd::g_Gui.subtabIndex = 2;
            ImGui::EndChild();

            ImGui::Spacing();

            if (gxd::g_Gui.subtabIndex == 0) {
                gxd::g_Gui.BeginGroupBox("Entities & Security", ImVec2(halfW, 240.0f));
                ImGui::Checkbox("Guards / Police / SWAT", &g_Cfg.showGuards);
                ImGui::Checkbox("Hostages / Civilians", &g_Cfg.showHostages);
                ImGui::Checkbox("Security Cameras", &g_Cfg.showCameras);
                ImGui::Checkbox("Money / Gold / Loot", &g_Cfg.showLoot);
                gxd::g_Gui.EndGroupBox();

                ImGui::SameLine(0, 12.0f);

                gxd::g_Gui.BeginGroupBox("Developer", ImVec2(halfW, 240.0f));
                ImGui::Checkbox("Show Debug Class Names", &g_Cfg.showDebug);
                ImGui::TextDisabled("Shows nearby actor class names.");
                gxd::g_Gui.EndGroupBox();
            } else if (gxd::g_Gui.subtabIndex == 1) {
                gxd::g_Gui.BeginGroupBox("ESP Elements", ImVec2(halfW, 300.0f));
                ImGui::Checkbox("2D Box", &g_Cfg.espBox);
                ImGui::Checkbox("Skeleton ESP", &g_Cfg.espSkeleton);
                ImGui::Checkbox("HP Bar", &g_Cfg.espHealthBar);
                ImGui::Checkbox("Weapon Name", &g_Cfg.espWeaponName);
                ImGui::Checkbox("Distance", &g_Cfg.espDistance);
                ImGui::Checkbox("Snaplines", &g_Cfg.espSnaplines);
                gxd::g_Gui.EndGroupBox();

                ImGui::SameLine(0, 12.0f);

                gxd::g_Gui.BeginGroupBox("Range", ImVec2(halfW, 300.0f));
                ImGui::SliderFloat("Max Distance", &g_Cfg.maxDistanceMeters, 20.0f, 300.0f, "%.0f m");
                gxd::g_Gui.EndGroupBox();
            } else {
                gxd::g_Gui.BeginGroupBox("Chams", ImVec2(halfW, 280.0f));
                ImGui::Checkbox("Character CustomDepth", &g_Cfg.chamsCustomDepth);
                ImGui::SliderInt("Stencil ID", &g_Cfg.chamsStencil, 1, 10);
                ImGui::Checkbox("Weapon Chams", &g_Cfg.weaponChams);
                ImGui::Checkbox("Weapon RGB Chams", &g_Cfg.weaponRgbChams);
                gxd::g_Gui.EndGroupBox();

                ImGui::SameLine(0, 12.0f);

                gxd::g_Gui.BeginGroupBox("Skybox", ImVec2(halfW, 280.0f));
                ImGui::Checkbox("Skybox Color", &g_Cfg.skyboxColor);
                ImGui::Checkbox("Skybox RGB", &g_Cfg.skyboxRgb);
                if (g_Cfg.skyboxColor && !g_Cfg.skyboxRgb) {
                    ImGui::ColorEdit3("Sky Color", &g_Cfg.skyR);
                }
                gxd::g_Gui.EndGroupBox();
            }
        } else if (gxd::g_Gui.tabIndex == 1) {
            gxd::g_Gui.BeginGroupBox("Get Money / Pull Loot", ImVec2(halfW, 420.0f));
            ImGui::SliderFloat("Drop Distance", &g_Cfg.pullDistance, 80.0f, 300.0f, "%.0f u");
            ImGui::Spacing();
            if (ImGui::Button("Get Money (Pull Cash)", ImVec2(-1.0f, 30.0f))) {
                PullLootToPlayer(true);
            }
            if (ImGui::Button("Get All Loot", ImVec2(-1.0f, 30.0f))) {
                PullLootToPlayer(false);
            }
            ImGui::Spacing();
            ImGui::TextColored(gxd::g_Gui.accentColor, "%s", g_StatusMsg);
            gxd::g_Gui.EndGroupBox();

            ImGui::SameLine(0, 12.0f);

            gxd::g_Gui.BeginGroupBox("Movement & Player", ImVec2(halfW, 420.0f));
            ImGui::Checkbox("Airbrake (Fly)", &g_Cfg.airbrake);
            ImGui::SliderFloat("Fly Speed", &g_Cfg.airbrakeSpeed, 400.0f, 5000.0f, "%.0f");
            ImGui::Checkbox("Rage Bunny Hop (Hold Space)", &g_Cfg.bunnyHop);
            if (g_Cfg.bunnyHop) {
                ImGui::SliderFloat("Bhop Speed", &g_Cfg.bhopSpeed, 600.0f, 3500.0f, "%.0f");
            }
            ImGui::Checkbox("Freecam", &g_Cfg.freecam);
            ImGui::Checkbox("TP on Freecam Close", &g_Cfg.freecamTeleportOnExit);
            ImGui::SliderFloat("Freecam Speed", &g_Cfg.freecamSpeed, 400.0f, 6000.0f, "%.0f");
            ImGui::Checkbox("FOV Changer", &g_Cfg.fovChanger);
            ImGui::SliderFloat("FOV", &g_Cfg.customFov, 60.0f, 150.0f, "%.0f");
            ImGui::Checkbox("Third Person", &g_Cfg.thirdPerson);
            ImGui::Checkbox("Disable Security", &g_Cfg.disableSecurity);
            ImGui::Checkbox("Godmode", &g_Cfg.godmode);
            if (ImGui::Button("Heal (Full HP)", ImVec2(-1.0f, 26.0f))) {
                ue4::GetGameThreadActions().pendingHeal = true;
            }
            gxd::g_Gui.EndGroupBox();
        } else if (gxd::g_Gui.tabIndex == 2) {
            gxd::g_Gui.BeginGroupBox("GXD Theme", ImVec2(halfW, 420.0f));
            ImGui::Checkbox("Dark Theme", &gxd::g_Gui.darkTheme);
            ImGui::Checkbox("Show Watermark", &g_Cfg.watermark);
            ImGui::ColorEdit3("Accent Color", &gxd::g_Gui.accentColor.x);
            gxd::g_Gui.EndGroupBox();

            ImGui::SameLine(0, 12.0f);

            gxd::g_Gui.BeginGroupBox("Configs (C:\\OAR_Configs)", ImVec2(halfW, 420.0f));
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##cfg_name", g_CfgName, sizeof(g_CfgName));
            if (ImGui::Button("Save", ImVec2(60.0f, 26.0f))) SaveConfig(g_CfgName);
            ImGui::SameLine();
            if (ImGui::Button("Load", ImVec2(60.0f, 26.0f))) LoadConfig(g_CfgName);
            ImGui::SameLine();
            if (ImGui::Button("Del", ImVec2(50.0f, 26.0f))) DeleteConfig(g_CfgName);
            ImGui::SameLine();
            if (ImGui::Button("Ref", ImVec2(50.0f, 26.0f))) RefreshConfigList();

            ImGui::BeginChild("##cfg_list", ImVec2(0.0f, 240.0f), true);
            for (const auto& cfg : g_CfgList) {
                if (ImGui::Selectable(cfg.c_str(), cfg == g_CfgName)) {
                    std::snprintf(g_CfgName, sizeof(g_CfgName), "%s", cfg.c_str());
                }
            }
            ImGui::EndChild();
            ImGui::TextColored(gxd::g_Gui.accentColor, "%s", g_CfgStatus);
            gxd::g_Gui.EndGroupBox();
        } else if (gxd::g_Gui.tabIndex == 3) {
            gxd::g_Gui.BeginGroupBox("Weapon Mods", ImVec2(halfW, 420.0f));
            ImGui::Checkbox("Infinite Ammo", &g_Cfg.weaponMods.infiniteAmmo);
            ImGui::Checkbox("No Recoil", &g_Cfg.weaponMods.noRecoil);
            ImGui::Checkbox("No Spread", &g_Cfg.weaponMods.noSpread);
            ImGui::Checkbox("Full Auto", &g_Cfg.weaponMods.fullAuto);
            ImGui::Checkbox("Rapid Fire", &g_Cfg.weaponMods.rapidFire);
            if (g_Cfg.weaponMods.rapidFire) {
                ImGui::SliderFloat("Fire Delay", &g_Cfg.weaponMods.fireDelay, 0.08f, 0.25f, "%.2f s");
            }
            ImGui::Checkbox("Custom Damage", &g_Cfg.weaponMods.customDamage);
            if (g_Cfg.weaponMods.customDamage) {
                ImGui::SliderFloat("Damage", &g_Cfg.weaponMods.damageValue, 50.0f, 5000.0f, "%.0f");
            }
            gxd::g_Gui.EndGroupBox();

            ImGui::SameLine(0, 12.0f);

            gxd::g_Gui.BeginGroupBox("Model Swapper", ImVec2(halfW, 420.0f));
            if (ImGui::Button("Scan Models", ImVec2(-1.0f, 26.0f))) {
                g_WeaponMeshes = ue4::GetLoadedWeaponMeshes();
                g_WeaponSummary = ue4::GetHeldWeaponsSummary();
                std::snprintf(g_ModelStatus, sizeof(g_ModelStatus), "Found %zu meshes.", g_WeaponMeshes.size());
            }
            if (ImGui::Button("Apply Selected", ImVec2(-1.0f, 26.0f))) {
                if (g_SelectedMeshIdx >= 0 && g_SelectedMeshIdx < static_cast<int>(g_WeaponMeshes.size())) {
                    auto& act = ue4::GetGameThreadActions();
                    act.pendingWeaponMeshName = g_WeaponMeshes[g_SelectedMeshIdx];
                    act.pendingApplyWeaponModel = true;
                    std::snprintf(g_ModelStatus, sizeof(g_ModelStatus), "Applied %s", g_WeaponMeshes[g_SelectedMeshIdx].c_str());
                } else {
                    std::snprintf(g_ModelStatus, sizeof(g_ModelStatus), "Select a mesh first.");
                }
            }
            ImGui::BeginChild("##mesh_list", ImVec2(0.0f, 220.0f), true);
            for (int i = 0; i < static_cast<int>(g_WeaponMeshes.size()); ++i) {
                if (ImGui::Selectable(g_WeaponMeshes[i].c_str(), g_SelectedMeshIdx == i)) {
                    g_SelectedMeshIdx = i;
                }
            }
            ImGui::EndChild();
            ImGui::TextColored(gxd::g_Gui.accentColor, "%s", g_ModelStatus);
            ImGui::TextDisabled("%s", g_WeaponSummary.c_str());
            gxd::g_Gui.EndGroupBox();
        } else if (gxd::g_Gui.tabIndex == 4) {
            gxd::g_Gui.BeginGroupBox("Aimbot & Silent", ImVec2(halfW, 420.0f));
            ImGui::Checkbox("Enable Aimbot", &g_Cfg.aimbot);
            ImGui::Checkbox("Silent Aim", &g_Cfg.silentAim);
            ImGui::Checkbox("Autoshot", &g_Cfg.autoshot);
            ImGui::Checkbox("Wall Shot", &g_Cfg.wallShot);
            if (g_Cfg.wallShot) {
                ImGui::SliderFloat("Wall Damage", &g_Cfg.wallShotDamage, 25.0f, 1000.0f, "%.0f");
            }
            ImGui::Checkbox("Show FOV Circle", &g_Cfg.showAimFov);
            ImGui::SliderFloat("Aimbot FOV", &g_Cfg.aimFov, 20.0f, 600.0f, "%.0f px");
            ImGui::SliderFloat("Smoothness", &g_Cfg.aimSmooth, 1.0f, 20.0f, "%.1f");
            gxd::g_Gui.EndGroupBox();

            ImGui::SameLine(0, 12.0f);

            gxd::g_Gui.BeginGroupBox("Target & Anti-Aim", ImVec2(halfW, 420.0f));
            const char* targets[] = {"Guards / Police", "Hostages / Civilians", "All"};
            const char* bones[] = {"Head", "Chest"};
            const char* keys[] = {"Left Alt", "Left Shift", "Mouse5 (Side)", "Right Mouse (RMB)", "Always On"};
            const char* aaModes[] = {"Off", "Spinbot", "Manual AA"};
            ImGui::Combo("Target", &g_Cfg.aimTargetType, targets, 3);
            ImGui::Combo("Bone", &g_Cfg.aimBone, bones, 2);
            ImGui::Combo("Aim Key", &g_Cfg.aimKey, keys, 5);
            ImGui::Spacing();
            ImGui::Combo("Anti-Aim", &g_Cfg.aaMode, aaModes, 3);
            if (g_Cfg.aaMode == 1) {
                ImGui::SliderFloat("Spin Speed", &g_Cfg.aaSpinSpeed, 180.0f, 2000.0f, "%.0f deg/s");
            } else if (g_Cfg.aaMode == 2) {
                ImGui::SliderFloat("Yaw Offset", &g_Cfg.aaManualYaw, -180.0f, 180.0f, "%.0f deg");
            }
            gxd::g_Gui.EndGroupBox();
        }
    }
    ImGui::EndChild();

    ImGui::End();
}

}
