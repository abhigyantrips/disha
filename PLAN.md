# Disha implementation plan

Disha is a local dashboard for Arch Linux and KDE Plasma on Wayland. Build it with Qt 6, Qt Quick/QML, C++, and CMake. A single session process owns a KDE StatusNotifierItem tray icon and a LayerShellQt dashboard surface.

## Milestone 1

- Provide a right-click tray menu for display selection, Idle and Primary modes, and quitting.
- Remember the selected display and mode across launches. While the chosen display is disconnected, keep the tray available and restore the dashboard when the display returns.
- Anchor the dashboard to all four edges of the chosen output. Use KWin's Bottom layer and reserve no workspace so regular and fullscreen apps can cover it. Keep the dashboard out of the taskbar.
- Show a centered local hours-and-minutes clock and full date over black in both modes. Use bundled Zen Dots with bold time and regular date, and Qt Quick's curve text renderer where available. Primary also shows a sticky note below the area reserved for tasks in the left quarter. The note accepts keyboard focus on click and saves locally. Idle does not take keyboard focus.
- Verify display selection, persistence, note focus, tray registration, and stacking on Plasma Wayland. Exercise reconnect where the session permits it. Record which behaviors were tested.

## Milestone 2

- Draw an OpenMeters-inspired Line spectrum along the bottom in both modes, covering up to 24% of the display height. Plot 20 Hz to 20 kHz from left to right on a logarithmic axis. Show an A-weighted primary trace with a raw secondary trace and omit grid and peak labels.
- Use a 2048-point Blackman–Harris FFT, a 341-sample hop, exponential averaging at 0.92, and four smoothing passes with radius 19. Start the color ramp at 20% and use the supplied transparent, purple, red, orange, amber, and yellow stops. Antialias the fill and traces using a device-pixel-wide feather.
- Schedule spectrum redraws at steady 60 Hz deadlines during playback. KWin and the output refresh rate determine presentation. Recede toward the bottom edge during silence and stop scheduling spectrum frames once the fade finishes. Use a passive monitor link so Disha does not keep the output device awake.
- Verify rendering, that frame updates stop in silence, default output changes, and recovery after restarting PipeWire. Measure idle and active resource use.

## Later milestones

- Show read-only TickTick tasks in the left quarter and today's Google Calendar events in the right quarter. Place both panes inside the Primary container, which uses the same outer inset on every edge. Use supported account sign-in in the system browser as needed, persist tokens in KWallet, and cache the last successful fetch. Check TickTick's coverage of Inbox and the user's task view before choosing its integration path.

## Build and run

On Arch, install the build dependencies with `sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-wayland layer-shell-qt kstatusnotifieritem libpipewire`. Run these commands from the project directory in your Plasma Wayland session.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/disha
```

Find **Disha** in Plasma's system tray. The first run follows Plasma's primary output. Choosing a display pins it by Wayland connector name. The clock uses a 24-hour format.

The spectrum uses the default playback device in the running PipeWire session. Anything played through that device, including system sounds, can animate the display.

## Milestone 1 verification

- The Release build and QML lint pass.
- The live Plasma session registered Disha in the tray. The exported menu switched modes, moved the dashboard to a different physical output, and quit the app. Starting a second instance left the first one running.
- In an isolated two-output KWin session, the dashboard stayed below a normal and a fullscreen window, remained on its display when the fullscreen window moved to the other output, and returned after its output was disabled and enabled. KWin marked the dashboard to skip the taskbar. A multiline note accepted mouse and keyboard input and survived a restart.

## Milestone 2 verification

- Synthetic 100 Hz, 1 kHz, and 6 kHz tones appeared in the expected bands. The primary trace attenuated 100 Hz relative to the raw trace, and the traces nearly coincided around 1 kHz.
- Rendered frames showed both traces over the supplied palette. Both dashboard modes stopped repainting after silence. In the isolated session, the capture followed a change in the default output and reconnected after a PipeWire restart.
- With the original 31 FPS cap, a short Release build sample in the isolated 1200 × 800 KWin session measured about 68 MiB proportional memory, no measurable CPU during silence, and about 15% of one core during playback.
