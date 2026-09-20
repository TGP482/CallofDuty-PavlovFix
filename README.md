# Call of Duty Pavlov Fix
## Installation
The latest version of [Call of Duty: Pavlov Fix](https://github.com/TGP482/CallofDuty-PavlovFix/releases) can be found in the Releases page.

### Game Setup
- After downloading Call of Duty: Pavlov Fix, extract the contents to your Call of Duty directory and overwrite all existing files when prompted.
- You can adjust the mod settings inside `PavlovFix.ini` located in the `plugins` folder.

## Features

### Display
- **Resolution List** - Fills the video options resolution list with every mode the monitor supports, instead of the fixed list the game shipped with.
- **FPS Limiter** - Caps the game's frame rate, either at your monitor's refresh rate automatically or at a value you pick.
- **Console HUD** - Uses the console HUD layout, with a larger compass, stance icon and hint text placed further in from the screen edges.
- **Hit Indicator** - Shows or hides the red marker pointing toward whoever hit you.

### Graphics
- **MSAA** - Added 2x to 8x multisample anti aliasing.
- **Anisotropic Filtering** - Forces the selected anisotropic filtering level on all textures.
- **Xbox 360 Gamma** - Uses the darker gamma curve of the Xbox 360 version.

### Field of View
- **Field of View** - Adjusts the base gameplay field of view.
- **Viewmodel Field of View** - Adjusts the first-person viewmodel field of view without affecting the gameplay one.

### Input
- **Raw Mouse Input** - Aiming reads the mouse directly.
- **Stance Toggles** - The crouch and prone keys also leave their stance, instead of standing up with the jump key only.

### Controller
- **Controller Support** - Added full XInput controller support, which the PC release never had.
- **Stick Layout** - Default or southpaw.
- **Button Layout** - Default, or the triggers and stick clicks swapped with each other.
- **Look Sensitivity** - Pad look speed on a 1 to 10 scale, separate from the mouse sensitivity.
- **Invert Axis** - Inverts pad look on either axis independently.
- **Vibration** - Rumble when firing, melee or taking damage.
- **Aim Assist** - Console aim assist. Aim slowdown over a target and a snap when aiming down the sights.

### General
- **Skip Intro** - Skips the startup logo videos.
- **Alt+F4** - Added the ability to close the game via Alt+F4.

### Fixes
- Fixed the stretched HUD above 4:3. HUD elements keep their shape and stay on the screen edge they belong to.
- Fixed the stretched menus and loading screens above 4:3, they now scale at 4:3.
- Fixed an issue where the weapon crosshair didn't scale properly with resolution.
- Fixed an issue where the screen was zoomed in at high DPI scaling.
- Fixed an issue where the game rendered at half brightness.
- Fixed an issue where HDR was disabled when launching the game.
- Fixed an issue where taking a screenshot at high resolutions failed with a Hunk_AllocateTempMemory error.

### Credits
- [ThirteenAG](https://github.com/ThirteenAG) - [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)
