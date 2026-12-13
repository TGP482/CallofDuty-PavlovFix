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
        uintptr_t nWindowCentreX;
        uintptr_t nWindowCentreY;
        uint8_t bMouseMove[10];
        size_t nMouseMoveSize;
    };

    // United Offensive encodes the same prologue's LEA EAX,[ESP] in three bytes instead of four, in
    // multiplayer too.
    static constexpr GameAddresses kBase
    {
        0x00450640, 0x008D6118, 0x008D5FA8,
        { 0x83, 0xEC, 0x08, 0x8D, 0x44, 0x24, 0x00, 0x50, 0xFF, 0x15 }, 10,
    };

    static constexpr GameAddresses kUO
    {
        0x00452900, 0x008EF7D8, 0x008EF668,
        { 0x83, 0xEC, 0x08, 0x8D, 0x04, 0x24, 0x50, 0xFF, 0x15 }, 9,
    };

    static constexpr GameAddresses kBaseMP
    {
        0x00466B70, 0x0093B398, 0x0093B228,
        { 0x83, 0xEC, 0x08, 0x8D, 0x44, 0x24, 0x00, 0x50, 0xFF, 0x15 }, 10,
    };

    static constexpr GameAddresses kUOMP
    {
        0x00469C20, 0x009CDBB8, 0x009CDA48,
        { 0x83, 0xEC, 0x08, 0x8D, 0x04, 0x24, 0x50, 0xFF, 0x15 }, 9,
    };

    static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

    constexpr int32_t nEventMouse = 3;
}

static std::atomic<int32_t> nAccumX = 0;
static std::atomic<int32_t> nAccumY = 0;
static std::atomic<int32_t> nAccumWheel = 0;
static std::atomic<bool> bRawReady = false;

static SafetyHookInline MouseMoveHook{};

// RIDEV_INPUTSINK delivers without focus too, so alt tab is checked here.
static LRESULT CALLBACK WndProc(HWND hWindow, UINT nMessage, WPARAM wParam, LPARAM lParam)
{
    if (nMessage == WM_INPUT && IsForeground())
    {
        RAWINPUT input{};
        UINT nSize = sizeof(input);

        const auto hInput = reinterpret_cast<HRAWINPUT>(lParam);
        const auto nRead = GetRawInputData(hInput, RID_INPUT, &input, &nSize, sizeof(RAWINPUTHEADER));
        if (nRead != static_cast<UINT>(-1) && input.header.dwType == RIM_TYPEMOUSE)
        {
            if ((input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0)
            {
                nAccumX += input.data.mouse.lLastX;
                nAccumY += input.data.mouse.lLastY;
            }

            if (input.data.mouse.usButtonFlags & RI_MOUSE_WHEEL)
                nAccumWheel += static_cast<SHORT>(input.data.mouse.usButtonData);

            if (input.data.mouse.lLastX || input.data.mouse.lLastY || input.data.mouse.usButtonFlags)
                SetPadActive(false);
        }
    }

    return DefWindowProcW(hWindow, nMessage, wParam, lParam);
}

// 120 a notch.
export int32_t TakeMouseWheel()
{
    return nAccumWheel.exchange(0);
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
    // The F10 panel's pointer moves freely, and nothing builds up for the view behind it.
    if (GameInputBlocked())
    {
        nAccumX = 0;
        nAccumY = 0;
        return;
    }

    const auto nCentreX = *reinterpret_cast<int32_t*>(mouse::g.nWindowCentreX);
    const auto nCentreY = *reinterpret_cast<int32_t*>(mouse::g.nWindowCentreY);
    SetCursorPos(nCentreX, nCentreY);

    const auto nX = nAccumX.exchange(0);
    const auto nY = nAccumY.exchange(0);

    if (nX || nY)
        QueueEvent(mouse::nEventMouse, nX, nY);
}

// The stock path stays if raw input never comes up, rather than leaving the game with no mouse.
static void InstallHooks()
{
    if (!WaitUntil([]() { return Matches(mouse::g.nMouseMove, mouse::g.bMouseMove, mouse::g.nMouseMoveSize); }))
        return;

    std::thread(InputThread).detach();

    for (int32_t nWait = 0; !bRawReady && nWait < 1000; ++nWait)
        Sleep(1);

    if (bRawReady)
        MouseMoveHook = safetyhook::create_inline(reinterpret_cast<void*>(mouse::g.nMouseMove), MouseMove_Hook);
}

class RawMouse
{
public:
    RawMouse()
    {
        PavlovFix::onInitEvent() += []() { std::thread(InstallHooks).detach(); };
    }
} RawMouse;
