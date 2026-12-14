module;

#include <common.hxx>
#include <vector>
#include <atomic>
#include <format>

export module cheats;

import common;

// Debug tools for the F10 panel, single player only.
namespace engine
{
    struct GameAddresses
    {
        uintptr_t nListFiles;    // FS_ListFiles(path, extension, filter, &count)
        uintptr_t nFree;         // the engine's own CRT free, which owns that list
        uintptr_t nCbufExecuteText;
        uint8_t bListFiles[5];
    };

    static constexpr GameAddresses kBase{ 0x00423E60, 0x0051B768, 0x00420AC0, { 0xB8, 0x70, 0x42, 0x00, 0x00 } };
    static constexpr GameAddresses kUO{ 0x00425260, 0x00527808, 0x00421FB0, { 0xB8, 0x6C, 0x42, 0x00, 0x00 } };
    static constexpr GameAddresses kNone{};

    static const auto& g = ForGame(kBase, kUO, kNone, kNone);

    static constexpr uint8_t bFree[] = { 0x6A, 0x0C, 0x68 };
    constexpr int32_t nExecAppend = 2;
}

// Entity 0 is the player. Bit 1 of its flags is the one the god command toggles.
namespace game
{
    struct GameAddresses
    {
        uintptr_t nEntities;
        size_t nFlags;
    };

    static constexpr GameAddresses kBase{ 0x0012FA80, 0x134 };
    static constexpr GameAddresses kUO{ 0x001549C0, 0x13C };
    static constexpr GameAddresses kNone{};

    static const auto& g = ForGame(kBase, kUO, kNone, kNone);

    constexpr uint32_t nGodMode = 1;
}

// One byte in each pmove copy keeps the clip full. Single player jumps over the decrement in
// PM_Weapon_Fire, United Offensive returns from PM_WeaponUseAmmo at once.
namespace ammo
{
    struct Patch
    {
        size_t nOffset;
        uint8_t nOriginal;
        uint8_t nPatched;
    };

    struct GameAddresses
    {
        Patch game;
        Patch cgame;
    };

    static constexpr GameAddresses kBase{ { 0xD2E0, 0x75, 0xEB }, { 0xC7B0, 0x75, 0xEB } };
    static constexpr GameAddresses kUO{ { 0xCFC0, 0xA1, 0xC3 }, { 0xC3B0, 0xA1, 0xC3 } };
    static constexpr GameAddresses kNone{};

    static const auto& g = ForGame(kBase, kUO, kNone, kNone);
}

export std::atomic<bool>& Invincibility()
{
    static std::atomic<bool> bOn = false;
    return bOn;
}

export std::atomic<bool>& InfiniteAmmo()
{
    static std::atomic<bool> bOn = false;
    return bOn;
}

// Every .bsp straight under maps, sorted.
export std::vector<std::string> ListLevels()
{
    std::vector<std::string> levels;
    if (IsMultiplayer() || !Matches(engine::g.nListFiles, engine::g.bListFiles, sizeof(engine::g.bListFiles)) ||
        !Matches(engine::g.nFree, engine::bFree, sizeof(engine::bFree)))
        return levels;

    using fnListFiles = char**(__cdecl*)(const char*, const char*, int32_t, int32_t*);
    using fnFree = void(__cdecl*)(void*);
    const auto ListFiles = reinterpret_cast<fnListFiles>(engine::g.nListFiles);
    const auto Free = reinterpret_cast<fnFree>(engine::g.nFree);

    int32_t nCount = 0;
    const auto ppFiles = ListFiles("maps", ".bsp", 0, &nCount);
    if (!ppFiles)
        return levels;

    for (int32_t i = 0; i < nCount; i++)
    {
        std::string name = ppFiles[i];
        if (name.ends_with(".bsp"))
            name.resize(name.size() - 4);

        levels.push_back(name);
        Free(ppFiles[i]);
    }

    Free(ppFiles);
    std::ranges::sort(levels);
    return levels;
}

export void LoadLevel(const std::string& name)
{
    if (IsMultiplayer())
        return;

    using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);
    const auto command = std::format("map {}\n", name);
    reinterpret_cast<fnCbufExecuteText>(engine::g.nCbufExecuteText)(engine::nExecAppend, command.c_str());
}

// Cleared once when turned off, so the console's god command still works.
static void UpdateGodMode(uintptr_t nGame)
{
    static bool bApplied = false;

    std::atomic_ref nFlags(*reinterpret_cast<uint32_t*>(nGame + game::g.nEntities + game::g.nFlags));
    if (Invincibility())
    {
        if (!(nFlags & game::nGodMode))
            nFlags.fetch_or(game::nGodMode);

        bApplied = true;
    }
    else if (bApplied)
    {
        nFlags.fetch_and(~game::nGodMode);
        bApplied = false;
    }
}

// Both dlls come back at a new load on every map or vid_restart, so the byte is checked each frame.
static void UpdateAmmoPatch(const wchar_t* szModule, const ammo::Patch& patch)
{
    const auto nModule = reinterpret_cast<uintptr_t>(GetModuleHandleW(szModule));
    if (!nModule)
        return;

    const auto pByte = reinterpret_cast<uint8_t*>(nModule + patch.nOffset);
    const auto bOn = InfiniteAmmo().load();
    const auto nFrom = bOn ? patch.nOriginal : patch.nPatched;
    const auto nTo = bOn ? patch.nPatched : patch.nOriginal;
    if (*pByte == nFrom)
        injector::WriteMemory<uint8_t>(pByte, nTo, true);
}

static void Update()
{
    if (IsMultiplayer())
        return;

    if (const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll())))
        UpdateGodMode(nGame);

    UpdateAmmoPatch(GameDll(), ammo::g.game);
    UpdateAmmoPatch(CgameDll(), ammo::g.cgame);
}

class Cheats
{
public:
    Cheats()
    {
        PavlovFix::onPresentEvent() += Update;
    }
} Cheats;
