module;

#include <common.hxx>
#include <atomic>
#include <cstring>

export module rawmouse;

import common;
import controller;

// IN_MouseMove turns the view from GetCursorPos deltas, so pointer acceleration and the pointer
// speed slider sit between the mouse and the aim, and a fast flick clamps at the screen edge. The
// hook feeds raw device counts to the same SE_MOUSE event instead, leaving m_filter, sensitivity
// and cl_mouseAccel to run as they did.
namespace mouse
{
    struct GameAddresses
    {
        uintptr_t nMouseMove;
        uintptr_t nSysQueEvent;
        uintptr_t nWindowCentreX;
        uintptr_t nWindowCentreY;
        uint8_t bMouseMove[10];
        size_t nMouseMoveSize;
    };

    // United Offensive encodes the same prologue's LEA EAX,[ESP] in three bytes instead of four.
    static constexpr GameAddresses kBase
    {
        0x00450640, 0x004522E0, 0x008D6118, 0x008D5FA8,
        { 0x83, 0xEC, 0x08, 0x8D, 0x44, 0x24, 0x00, 0x50, 0xFF, 0x15 }, 10,
    };

    static constexpr GameAddresses kUO
    {
        0x00452900, 0x00454590, 0x008EF7D8, 0x008EF668,
        { 0x83, 0xEC, 0x08, 0x8D, 0x04, 0x24, 0x50, 0xFF, 0x15 }, 9,
    };

    static const auto& g = ForGame(kBase, kUO);

    constexpr int32_t nEventMouse = 3;
}

static std::atomic<int32_t> nAccumX = 0;
static std::atomic<int32_t> nAccumY = 0;
static std::atomic<bool> bRawReady = false;

static SafetyHookInline MouseMoveHook{};

// Sys_QueEvent takes its timestamp in EAX and the rest on the stack; zero makes it stamp the event.
static void QueueEvent(int32_t nType, int32_t nValue, int32_t nValue2)
{
    const uintptr_t pFunction = mouse::g.nSysQueEvent;

    __asm
    {
        push 0
        push 0
        push nValue2
        push nValue
        push nType
        xor eax, eax
        call pFunction
        add esp, 0x14
    }
}

// RIDEV_INPUTSINK delivers with or without focus, so the focus test lives here and alt-tab still
// stops the view moving.
static bool ForegroundIsGame()
{
    DWORD nProcessId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &nProcessId);
    return nProcessId == GetCurrentProcessId();
}

static LRESULT CALLBACK WndProc(HWND hWindow, UINT nMessage, WPARAM wParam, LPARAM lParam)
{
    if (nMessage == WM_INPUT && ForegroundIsGame())
    {
        RAWINPUT input{};
        UINT nSize = sizeof(input);

        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &input, &nSize, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1)
            && input.header.dwType == RIM_TYPEMOUSE)
        {
            if ((input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0)
            {
                nAccumX += input.data.mouse.lLastX;
                nAccumY += input.data.mouse.lLastY;
            }

            if (input.data.mouse.lLastX || input.data.mouse.lLastY || input.data.mouse.usButtonFlags)
                SetPadActive(false);
        }
    }

    return DefWindowProcW(hWindow, nMessage, wParam, lParam);
}

// Not the game's window: it owns that window procedure and recreates the window on a vid_restart,
// either of which drops the deltas. A message only window of our own, with its own pump.
static void InputThread()
{
    WNDCLASSEXW windowClass{ sizeof(windowClass) };
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"PavlovFixRawInput";
    RegisterClassExW(&windowClass);

    HWND hWindow = CreateWindowExW(0, windowClass.lpszClassName, nullptr, 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, windowClass.hInstance, nullptr);

    RAWINPUTDEVICE device{ 0x01, 0x02, RIDEV_INPUTSINK, hWindow };

    if (!hWindow || !RegisterRawInputDevices(&device, 1, sizeof(device)))
        return;

    bRawReady = true;

    for (MSG message{}; GetMessageW(&message, nullptr, 0, 0) > 0; )
        DispatchMessageW(&message);
}

// Replaces IN_MouseMove outright. The centring stays, it is what keeps the pointer off the screen
// edges while the game holds it; only the deltas change source.
static void __cdecl MouseMove_Hook()
{
    SetCursorPos(*reinterpret_cast<int32_t*>(mouse::g.nWindowCentreX), *reinterpret_cast<int32_t*>(mouse::g.nWindowCentreY));

    const auto nX = nAccumX.exchange(0);
    const auto nY = nAccumY.exchange(0);

    if (nX || nY)
        QueueEvent(mouse::nEventMouse, nX, nY);
}

// The exe arrives packed, so the engine's code only shows up once its own stub has run. The stock
// path stays in place if raw input never comes up, rather than leaving the game with no mouse.
static void InstallHooks()
{
    for (int32_t i = 0; i < 3000; ++i)
    {
        if (std::memcmp(reinterpret_cast<const void*>(mouse::g.nMouseMove), mouse::g.bMouseMove, mouse::g.nMouseMoveSize) == 0)
        {
            std::thread(InputThread).detach();

            for (int32_t nWait = 0; !bRawReady && nWait < 1000; ++nWait)
                Sleep(1);

            if (bRawReady)
                MouseMoveHook = safetyhook::create_inline(reinterpret_cast<void*>(mouse::g.nMouseMove), MouseMove_Hook);

            return;
        }

        Sleep(5);
    }
}

class RawMouse
{
public:
    RawMouse()
    {
        PavlovFix::onInitEvent() += []() { std::thread(InstallHooks).detach(); };
    }
} RawMouse;
