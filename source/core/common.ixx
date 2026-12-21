module;

#include <common.hxx>
#include <stacktrace>
#include <atomic>

export module common;

export class PavlovFix
{
public:
    class Event
    {
        std::vector<std::pair<int, std::function<void()>>> handlers;

    public:
        // Default priority keeps static init order across modules, so do not rely on it.
        void operator+=(std::function<void()>&& handler) { add(std::move(handler), 100); }

        // Lower runs first, ties keep registration order.
        void add(std::function<void()>&& handler, int priority) { handlers.emplace_back(priority, std::move(handler)); }

        void executeAll() const
        {
            auto ordered = handlers;
            const auto ByPriority = [](const auto& a, const auto& b) { return a.first < b.first; };
            std::stable_sort(ordered.begin(), ordered.end(), ByPriority);
            for (auto& handler : ordered)
                handler.second();
        }
    };

    static Event& onStartupPromptEvent() { static Event e; return e; }
    static Event& onInitEvent() { static Event e; return e; }
    static Event& onIniFileChange() { static Event e; return e; }
    static Event& onShutdownEvent() { static Event e; return e; }
    // Once per main loop on the main thread, minimized or not.
    static Event& onFrameEvent() { static Event e; return e; }
    // Over the menus and the console, where the HUD text and pictures can still be drawn.
    static Event& onOverlayEvent() { static Event e; return e; }
    // Last thing before each wglSwapBuffers, with the game's context current.
    static Event& onPresentEvent() { static Event e; return e; }
};

// Set while the F10 panel holds the keyboard, mouse and pad.
export inline std::atomic<bool>& GameInputBlocked()
{
    static std::atomic<bool> bBlocked = false;
    return bBlocked;
}

// Applies a setting now and again on every ini re-read.
export inline void ApplyAndWatch(std::function<void()> fn)
{
    fn();
    PavlovFix::onIniFileChange() += std::function<void()>(std::move(fn));
}

export template<class T = std::filesystem::path>
T GetModulePath(HMODULE hModule)
{
    static constexpr auto INITIAL_BUFFER_SIZE = MAX_PATH;
    static constexpr auto MAX_ITERATIONS = 7;

    if constexpr (std::is_same_v<T, std::filesystem::path>)
    {
        std::u16string ret;
        std::filesystem::path pathret;
        auto bufferSize = INITIAL_BUFFER_SIZE;
        for (size_t iterations = 0; iterations < MAX_ITERATIONS; ++iterations)
        {
            ret.resize(bufferSize);
            auto charsReturned = GetModuleFileNameW(hModule, (LPWSTR)&ret[0], bufferSize);
            if (charsReturned < ret.length())
            {
                ret.resize(charsReturned);
                pathret = ret;
                return pathret;
            }
            bufferSize *= 2;
        }
    }
    else
    {
        T ret;
        auto bufferSize = INITIAL_BUFFER_SIZE;
        for (size_t iterations = 0; iterations < MAX_ITERATIONS; ++iterations)
        {
            ret.resize(bufferSize);
            size_t charsReturned = 0;
            if constexpr (std::is_same_v<T, std::string>)
                charsReturned = GetModuleFileNameA(hModule, &ret[0], bufferSize);
            else
                charsReturned = GetModuleFileNameW(hModule, &ret[0], bufferSize);
            if (charsReturned < ret.length())
            {
                ret.resize(charsReturned);
                return ret;
            }
            bufferSize *= 2;
        }
    }
    return T();
}

export template<class T = std::filesystem::path>
T GetThisModulePath()
{
    HMODULE hm = NULL;
    constexpr DWORD nFlags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    GetModuleHandleExW(nFlags, (LPCWSTR)&PavlovFix::onInitEvent, &hm);
    T r = GetModulePath<T>(hm);
    if constexpr (std::is_same_v<T, std::filesystem::path>)
        return r.parent_path();
    else if constexpr (std::is_same_v<T, std::string>)
        return r.substr(0, r.find_last_of("/\\") + 1);
    else
        return r.substr(0, r.find_last_of(L"/\\") + 1);
}

export template<class T = std::filesystem::path>
T GetExeModulePath()
{
    T r = GetModulePath<T>(NULL);
    if constexpr (std::is_same_v<T, std::filesystem::path>)
        return r.parent_path();
    else if constexpr (std::is_same_v<T, std::string>)
        return r.substr(0, r.find_last_of("/\\") + 1);
    else
        return r.substr(0, r.find_last_of(L"/\\") + 1);
}

export template<class T = std::filesystem::path>
T GetExeModuleName()
{
    const T moduleFileName = GetModulePath<T>(NULL);
    if constexpr (std::is_same_v<T, std::filesystem::path>)
        return moduleFileName.filename();
    else if constexpr (std::is_same_v<T, std::string>)
        return moduleFileName.substr(moduleFileName.find_last_of("/\\") + 1);
    else
        return moduleFileName.substr(moduleFileName.find_last_of(L"/\\") + 1);
}

// United Offensive ships its own exe and its own copies of the three game dlls.
export inline bool IsUnitedOffensive()
{
    static const bool bUO = []()
    {
        const auto szName = GetExeModuleName<std::string>();
        return szName.find("UO") != std::string::npos || szName.find("uo") != std::string::npos;
    }();

    return bUO;
}

// CoDMP.exe and CoDUOMP.exe, which load their own _mp dlls from the game folder.
export inline bool IsMultiplayer()
{
    static const bool bMP = []()
    {
        const auto szName = GetExeModuleName<std::string>();
        return szName.find("MP") != std::string::npos || szName.find("mp") != std::string::npos;
    }();

    return bMP;
}

export inline const wchar_t* GameDll()
{
    if (IsMultiplayer())
        return IsUnitedOffensive() ? L"uo_game_mp_x86.dll" : L"game_mp_x86.dll";
    return IsUnitedOffensive() ? L"uo_gamex86.dll" : L"gamex86.dll";
}

export inline const wchar_t* CgameDll()
{
    if (IsMultiplayer())
        return IsUnitedOffensive() ? L"uo_cgame_mp_x86.dll" : L"cgame_mp_x86.dll";
    return IsUnitedOffensive() ? L"uo_cgamex86.dll" : L"cgamex86.dll";
}

export inline const wchar_t* UiDll()
{
    if (IsMultiplayer())
        return IsUnitedOffensive() ? L"uo_ui_mp_x86.dll" : L"ui_mp_x86.dll";
    return IsUnitedOffensive() ? L"uo_uix86.dll" : L"uix86.dll";
}

export template<class T>
const T& ForGame(const T& base, const T& uo, const T& baseMp, const T& uoMp)
{
    if (IsMultiplayer())
        return IsUnitedOffensive() ? uoMp : baseMp;
    return IsUnitedOffensive() ? uo : base;
}

// Asks the engine through the game dll, which has to be loaded. Single player only.
export inline std::string GameCvarText(const char* szName)
{
    using Syscall_t = intptr_t(__cdecl*)(intptr_t, ...);
    constexpr uintptr_t nSyscallBase = 0xA4834;
    constexpr uintptr_t nSyscallUO = 0xAB8BC;
    constexpr int32_t nCvarString = 0x0B;

    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    const auto nSyscall = IsUnitedOffensive() ? nSyscallUO : nSyscallBase;
    const auto Syscall = *reinterpret_cast<Syscall_t*>(nGame + nSyscall);
    char szText[256]{};
    Syscall(nCvarString, szName, szText, sizeof(szText));
    return szText;
}

export inline bool Matches(uintptr_t nAddress, const void* pBytes, size_t nLength)
{
    return memcmp(reinterpret_cast<const void*>(nAddress), pBytes, nLength) == 0;
}

// The exe arrives packed, so engine code only shows up once its own stub has run.
export template<class F>
bool WaitUntil(F ready)
{
    for (int32_t i = 0; i < 3000; ++i, Sleep(5))
        if (ready())
            return true;
    return false;
}

export template<size_t N>
bool WaitForCode(uintptr_t nAddress, const uint8_t (&bCode)[N])
{
    return WaitUntil([&]() { return Matches(nAddress, bCode, N); });
}

export inline bool IsForeground()
{
    DWORD nProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &nProcess);
    return nProcess == GetCurrentProcessId();
}

// Walks the call stack for Ultimate ASI Loader, so one binary works as a UAL plugin or on its own.
export bool IsUALPresent()
{
    for (const auto& entry : std::stacktrace::current())
    {
        constexpr DWORD nFlags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
        HMODULE hModule = NULL;
        if (GetModuleHandleExA(nFlags, (LPCSTR)entry.native_handle(), &hModule) &&
            GetProcAddress(hModule, "IsUltimateASILoader"))
            return true;
    }
    return false;
}

export class CallbackHandler
{
public:
    static inline void RegisterCallback(std::wstring_view module_name, std::function<void()>&& fn)
    {
        if (module_name.empty() || GetModuleHandleW(module_name.data()) != NULL)
        {
            fn();
        }
        else
        {
            RegisterDllNotification();
            GetOnModuleLoadCallbackList().emplace(module_name, std::forward<std::function<void()>>(fn));
        }
    }

private:
    struct Comparator
    {
        bool operator()(const std::wstring& s1, const std::wstring& s2) const
        {
            return _wcsicmp(s1.c_str(), s2.c_str()) < 0;
        }
    };

    // Several modules wait on the same dll.
    static inline std::multimap<std::wstring, std::function<void()>, Comparator>& GetOnModuleLoadCallbackList()
    {
        static std::multimap<std::wstring, std::function<void()>, Comparator> onModuleLoad;
        return onModuleLoad;
    }

    static inline void invokeOnModuleLoad(std::wstring_view module_name)
    {
        const auto range = GetOnModuleLoadCallbackList().equal_range(module_name.data());
        for (auto it = range.first; it != range.second; ++it)
            it->second();
    }

    typedef NTSTATUS(NTAPI* _LdrRegisterDllNotification)(ULONG, PVOID, PVOID, PVOID);

    struct LDR_DLL_LOADED_NOTIFICATION_DATA
    {
        ULONG Flags;
        PUNICODE_STRING FullDllName;
        PUNICODE_STRING BaseDllName;
        PVOID DllBase;
        ULONG SizeOfImage;
    };

    static inline void CALLBACK LdrDllNotification(ULONG NotificationReason,
        LDR_DLL_LOADED_NOTIFICATION_DATA* NotificationData, PVOID)
    {
        static constexpr auto LDR_DLL_NOTIFICATION_REASON_LOADED = 1;
        if (NotificationReason == LDR_DLL_NOTIFICATION_REASON_LOADED)
            invokeOnModuleLoad(NotificationData->BaseDllName->Buffer);
    }

    static inline void RegisterDllNotification()
    {
        static void* cookie = nullptr;
        const auto pRegister = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification");
        const auto LdrRegisterDllNotification = (_LdrRegisterDllNotification)pRegister;
        if (LdrRegisterDllNotification && !cookie)
            LdrRegisterDllNotification(0, LdrDllNotification, 0, &cookie);
    }
};
