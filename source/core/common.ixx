module;

#include <common.hxx>
#include <stacktrace>

export module common;

export class PavlovFix
{
public:
    template<typename... Args>
    class Event : public std::function<void(Args...)>
    {
    public:
        using std::function<void(Args...)>::function;

    private:
        std::vector<std::pair<int, std::function<void(Args...)>>> handlers;

    public:
        // Default leaves registration order, i.e. static init order across modules, so do not rely on it.
        static constexpr auto nDefaultPriority = 100;

        void operator+=(std::function<void(Args...)>&& handler)
        {
            add(std::move(handler), nDefaultPriority);
        }

        // Lower runs first. Equal priorities keep the order they were registered in.
        void add(std::function<void(Args...)>&& handler, int priority)
        {
            handlers.emplace_back(priority, std::move(handler));
        }

        void executeAll(Args... args) const
        {
            auto ordered = handlers;
            std::stable_sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) { return left.first < right.first; });

            for (auto& handler : ordered)
                handler.second(args...);
        }
    };

public:
    static Event<>& onInitEvent()
    {
        static Event<> InitEvent;
        return InitEvent;
    }
    // Modal prompts answered before loading continues; main thread, ahead of onInitEvent.
    static Event<>& onStartupPromptEvent()
    {
        static Event<> StartupPromptEvent;
        return StartupPromptEvent;
    }
    // Fires once the engine is unpacked and running, where patterns can resolve.
    static Event<>& onGameInitEvent()
    {
        static Event<> GameInitEvent;
        return GameInitEvent;
    }
    static Event<>& onIniFileChange()
    {
        static Event<> IniFileChange;
        return IniFileChange;
    }
    static Event<>& onShutdownEvent()
    {
        static Event<> ShutdownEvent;
        return ShutdownEvent;
    }
};

// Applies a setting now and again on every ini re-read.
export inline void ApplyAndWatch(std::function<void()> fn)
{
    fn();
    PavlovFix::onIniFileChange() += std::function<void()>(std::move(fn));
}

// Extra switches handed to the engine through GetCommandLineA. The engine applies +set lines after
// config.cfg, so a switch added here beats whatever the config holds. Append during init only: the
// line is frozen the first time the engine asks for it.
static inline SafetyHookInline GetCommandLineAHook{};

static inline std::string& CommandLineText()
{
    static std::string text;
    return text;
}

static LPSTR WINAPI GetCommandLineA_Hook()
{
    // The engine keeps the pointer it was handed, so the buffer has to stop moving here.
    static std::string frozen = CommandLineText();
    return frozen.data();
}

export bool CommandLineHas(std::string_view name)
{
    const std::string_view line = CommandLineText().empty() ? GetCommandLineA() : CommandLineText();

    return std::search(line.begin(), line.end(), name.begin(), name.end(),
        [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); }) != line.end();
}

export void AppendCommandLineSwitch(std::string_view switches)
{
    auto& text = CommandLineText();
    if (text.empty())
        text = GetCommandLineA();

    text += ' ';
    text += switches;

    // Before the CRT startup of a Steam wrapped exe parses it, and before WinMain.
    static std::once_flag flag;
    std::call_once(flag, []() { GetCommandLineAHook = safetyhook::create_inline(&GetCommandLineA, GetCommandLineA_Hook); });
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
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&PavlovFix::onInitEvent, &hm);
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

export inline const wchar_t* GameDll() { return IsUnitedOffensive() ? L"uo_gamex86.dll" : L"gamex86.dll"; }
export inline const wchar_t* CgameDll() { return IsUnitedOffensive() ? L"uo_cgamex86.dll" : L"cgamex86.dll"; }
export inline const wchar_t* UiDll() { return IsUnitedOffensive() ? L"uo_uix86.dll" : L"uix86.dll"; }

// Picks between a base game value and its United Offensive counterpart.
export template<class T>
const T& ForGame(const T& base, const T& uo) { return IsUnitedOffensive() ? uo : base; }

// The exe arrives packed, so engine code only shows up once its own stub has run.
export template<size_t N>
bool WaitForCode(uintptr_t nAddress, const uint8_t (&bCode)[N])
{
    for (int32_t i = 0; i < 3000; ++i, Sleep(5))
        if (memcmp(reinterpret_cast<void*>(nAddress), bCode, N) == 0)
            return true;
    return false;
}

export inline bool IsModuleUAL(HMODULE mod)
{
    return GetProcAddress(mod, "IsUltimateASILoader") != NULL;
}

// Walks the call stack for Ultimate ASI Loader, so one binary works as a UAL plugin or on its own.
export bool IsUALPresent()
{
    for (const auto& entry : std::stacktrace::current())
    {
        HMODULE hModule = NULL;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)entry.native_handle(), &hModule))
        {
            if (IsModuleUAL(hModule))
                return true;
        }
    }
    return false;
}

export class CallbackHandler
{
public:
    static inline void RegisterCallback(std::function<void()>&& fn)
    {
        fn();
    }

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
            std::wstring str1(s1.length(), ' ');
            std::wstring str2(s2.length(), ' ');
            std::transform(s1.begin(), s1.end(), str1.begin(), tolower);
            std::transform(s2.begin(), s2.end(), str2.begin(), tolower);
            return str1 < str2;
        }
    };

    // A multimap because more than one module waits on the same dll, and map::emplace keeps the
    // first entry for a key and silently drops the rest.
    static inline std::multimap<std::wstring, std::function<void()>, Comparator>& GetOnModuleLoadCallbackList()
    {
        static std::multimap<std::wstring, std::function<void()>, Comparator> onModuleLoad;
        return onModuleLoad;
    }

    static inline void invokeOnModuleLoad(std::wstring_view module_name)
    {
        auto& list = GetOnModuleLoadCallbackList();
        const auto range = list.equal_range(module_name.data());

        for (auto it = range.first; it != range.second; ++it)
            it->second();
    }

    typedef NTSTATUS(NTAPI* _LdrRegisterDllNotification)(ULONG, PVOID, PVOID, PVOID);

    typedef struct _LDR_DLL_LOADED_NOTIFICATION_DATA
    {
        ULONG Flags;
        PUNICODE_STRING FullDllName;
        PUNICODE_STRING BaseDllName;
        PVOID DllBase;
        ULONG SizeOfImage;
    } LDR_DLL_LOADED_NOTIFICATION_DATA, LDR_DLL_UNLOADED_NOTIFICATION_DATA, * PLDR_DLL_LOADED_NOTIFICATION_DATA;

    typedef union _LDR_DLL_NOTIFICATION_DATA
    {
        LDR_DLL_LOADED_NOTIFICATION_DATA Loaded;
        LDR_DLL_UNLOADED_NOTIFICATION_DATA Unloaded;
    } LDR_DLL_NOTIFICATION_DATA, * PLDR_DLL_NOTIFICATION_DATA;

    static inline void CALLBACK LdrDllNotification(ULONG NotificationReason, PLDR_DLL_NOTIFICATION_DATA NotificationData, PVOID Context)
    {
        static constexpr auto LDR_DLL_NOTIFICATION_REASON_LOADED = 1;
        if (NotificationReason == LDR_DLL_NOTIFICATION_REASON_LOADED)
            invokeOnModuleLoad(NotificationData->Loaded.BaseDllName->Buffer);
    }

    static inline void RegisterDllNotification()
    {
        LdrRegisterDllNotification = (_LdrRegisterDllNotification)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification");
        if (LdrRegisterDllNotification && !cookie)
            LdrRegisterDllNotification(0, LdrDllNotification, 0, &cookie);
    }

private:
    static inline _LdrRegisterDllNotification LdrRegisterDllNotification;
    static inline void* cookie;
public:
    static inline std::once_flag flag;
};

// Returns the first pattern that resolves, so one patch body covers several game versions.
export template <size_t count = 1, typename... Args>
hook::pattern find_pattern(Args... args)
{
    hook::pattern pattern;
    ((pattern = hook::pattern(args), !pattern.count_hint(count).empty()) || ...);
    return pattern;
}

export class raw_mem
{
public:
    raw_mem(injector::memory_pointer_tr addr, std::initializer_list<uint8_t> bytes, bool offset_back = false)
    {
        ptr = addr.as_int() - (offset_back ? bytes.size() : 0);
        new_code.assign(std::move(bytes));
        old_code.resize(new_code.size());
        ReadMemoryRaw(ptr, old_code.data(), old_code.size(), true);
    }

    void Write()
    {
        std::lock_guard g(mtx);
        WriteMemoryRaw(ptr, new_code.data(), new_code.size(), true);
    }

    void Restore()
    {
        std::lock_guard g(mtx);
        WriteMemoryRaw(ptr, old_code.data(), old_code.size(), true);
    }

    void Set(bool bOn)
    {
        bOn ? Write() : Restore();
    }

    size_t Size() const
    {
        return old_code.size();
    }

private:
    // injector's scoped_unprotect has no synchronisation: two threads unprotecting the same page race,
    // and either can reprotect under the other's memcpy. One lock covers every patch.
    static inline std::mutex mtx;

    injector::memory_pointer ptr;
    std::vector<uint8_t> old_code;
    std::vector<uint8_t> new_code;
};
