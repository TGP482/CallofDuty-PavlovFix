# Call of Duty Pavlov Fix
<img width="2924" height="886" alt="image" src="https://github.com/user-attachments/assets/a253764f-2b2e-4c71-abbd-e17f390842bd" />

## Installation
The latest version of [Call of Duty: Pavlov Fix](https://github.com/TGP482/CallofDuty-PavlovFix/releases) can be found in the Releases page.

### Game Setup
- After downloading Call of Duty: Pavlov Fix, extract the contents to your Call of Duty directory and overwrite all existing files when prompted.
- You can adjust the mod settings inside the in-game options menu whilst the game is running, or through the Settings overlay, which is opened with <kbd>F10</kbd> by default. They can also be adjusted inside `CODPavlovFix.ini` located in the `plugins` folder.
- Both the base game and the United Offensive expansion are supported in single player and multiplayer, as well as the United Fronts mod, with the same settings applying to each.
  <img width="3840" height="2160" alt="202610~1" src="https://github.com/user-attachments/assets/f76143df-77e0-4496-bd0b-c6f88b543401" />


> [!NOTE]
> Linux / Steam Deck will need the following command to launch the game:
```
WINEDLLOVERRIDES="winmm,dsound=n,b" %command%
```

## Features

### Display
- **Resolution List** - Fills the video options resolution list with every mode the monitor supports, instead of the fixed list the game shipped with.
- **Internal Resolution** - Added the option to change the internal resolution to a custom value, to allow for supersampling and downscaling.
- **Scaling Filter** - Sets the internal resolution scaling filter.
- **FPS Limiter** - Caps the game's frame rate, either at your monitor's refresh rate automatically or at a value you pick.
- **FPS Counter** - Shows a frame rate counter in the top left corner.
- **HUD Scale** - Switch between the PC HUD and the console one, which has a larger compass, stance icon and hint text, further in from the screen edges.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/ce3952ef-4f62-4008-9a29-86c5085c5032"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/c5bec753-8c54-4002-9c52-1f47fcfdd7d2"></td>
    </tr>
    <tr>
      <td align="center">Before</td>
      <td align="center">After</td>
    </tr>
  </table>
</div>

- **Hit Indicator** - Shows the red marker pointing at whoever hit you.

### Graphics
- **MSAA** - Added 2x to 8x multisample anti aliasing.
- **Subpixel Morphological Antialiasing (SMAA)** - Enables SMAA to smooth jagged edges across the whole frame with a softer image. SMAA also smooths alpha-tested edges such as fences and foliage, and can be combined with MSAA.
- **Anisotropic Filtering** - Forces the selected anisotropic filtering level on all textures.
- **Xbox 360 Gamma** - Uses the darker gamma curve of the Xbox 360 version.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/ccb0aa26-de28-468d-8e69-3e881c3ba54d"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/cf91bcc1-2c56-4496-a0e5-80737ca88bee"></td>
    </tr>
    <tr>
      <td align="center">Off</td>
      <td align="center">On</td>
    </tr>
  </table>
</div>

- **Ambient Occlusion** - Added screen space ambient occlusion support, soft contact shadows where surfaces meet.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/e0ebc6c7-d9d3-4421-a58f-343e86b0b0ac"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/116d72a2-3cc4-4fdc-b5aa-ddfa550b1a7f"></td>
    </tr>
    <tr>
      <td align="center">Off</td>
      <td align="center">On</td>
    </tr>
  </table>
</div>

- **Shadows** - Added soft sun shadows cast by characters, vehicles and props onto the world, similar to Call of Duty 2.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/c73813ec-bc59-47d6-bb9d-14d17a3399fa"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/3187ac39-29c2-484d-91af-0a4bfb640196"></td>
    </tr>
    <tr>
      <td align="center">Off</td>
      <td align="center">On</td>
    </tr>
  </table>
</div>

- **Draw Distance** - Keeps characters, trees, foliage and props drawn at full detail from further away, by up to 8x.
- **Pickup Glow** - Shows the pulsing glow on health kits, grenade crates and other pickups.
- **Objective Glow** - Shows the pulsing gold glow on objectives such as explosives, documents and radios.

### Field of View
- **Field of View** - Adjusts the base gameplay field of view.
- **Viewmodel Field of View** - Adjusts the first-person viewmodel field of view without affecting the gameplay one.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/3520e25e-5c92-47a9-bf39-68ed74303837"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/19e00a93-90b2-489e-af1d-83575c84e57c"></td>
    </tr>
    <tr>
      <td align="center">80°</td>
      <td align="center">120°</td>
    </tr>
  </table>
</div>

### Audio
- **EAX** - Restores the Creative Labs EAX sound providers in the sound options through DSOAL.

### Input
- **Raw Mouse Input** - Aiming reads the mouse directly.
- **Mouse 4 and Mouse 5** - The side mouse buttons can be bound in the controls menu.
- **Menu Option Cycling** - Menu options now cycle both ways with the left and right arrow keys or the D-pad, instead of forward only with a click.

### Controller
- **Controller Support** - Added full SDL3 controller support.
- **Stick Layout** - Default or southpaw.
- **Button Layout** - Default, or the triggers and stick clicks swapped with each other.
- **Look Sensitivity** - Gamepad look speed from 0.1 to 20.0, separate from the mouse sensitivity.
- **Invert Axis** - Inverts gamepad look on either axis independently.
- **Vibration Strength** - Rumble strength when firing, melee or taking damage, from 0% to 200%.
- **Aim Assist** - Console aim assist. Aim slowdown over a target and a snap when aiming down the sights, similar to Call of Duty 2.

### General
- **Skip Intro** - Skips the startup logo videos.
- **Pause On Focus Loss** - Pauses the game and its sound while the window is in the background or minimized.
- **Achievements** - Implemented achievements from the Xbox 360 version.
- **Mission Select** - Replay any mission you have reached from the main menu, on any difficulty.
- **Alt+F4** - Added the ability to close the game via Alt+F4.
- **Large Address Aware** - Patches the executable to increase the memory limit from 2 GB to 4 GB (may improve stability).

### Fixes
- Fixed the stretched HUD above 4:3. HUD elements keep their shape and stay on the screen edge they belong to.
<div align="center">
  <table>
    <tr>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/0527827c-edc4-43e9-be4d-ded738cf4c21"></td>
      <td width="50%"><img style="width:100%" src="https://github.com/user-attachments/assets/f667f15d-3c60-4b70-8023-9306db8908c8"></td>
    </tr>
    <tr>
      <td align="center">Before</td>
      <td align="center">After</td>
    </tr>
  </table>
</div>

- Fixed the stretched menus and loading screens above 4:3, they now scale at 4:3.
- Fixed an issue where the weapon crosshair didn't scale properly with resolution.
- Fixed an issue where the screen was zoomed in at high DPI scaling.
- Fixed an issue where the game rendered at half brightness.
- Fixed an issue where HDR was disabled when launching the game.
- Fixed an issue where intro videos were skipped on fast PCs.
- Fixed an issue where United Offensive's videos ignored the volume slider.
- Fixed an issue where Alt+Tab didn't work in fullscreen.
- Fixed an issue where closing the game through Steam left it running in the background.
- Fixed an issue where taking a screenshot at high resolutions failed with a Hunk_AllocateTempMemory error.

### Credits
- [ThirteenAG](https://github.com/ThirteenAG) - [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)
