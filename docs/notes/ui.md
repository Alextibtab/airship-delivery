# Debug UI notes

The debug overlay is drawn with [Dear ImGui](https://github.com/ocornut/imgui) (MIT licence), wrapped by the `airship.ui` module. No other module includes ImGui.

![The debug panel](../images/debug-overlay.png)

## Immediate mode

Most UI libraries are "retained": you create a button object, keep it, and get a callback when it is clicked. ImGui is "immediate": there are no objects. Every frame the code describes what is on screen, in order, and the call that describes a button also returns whether it was clicked this frame:

```cpp
if (ImGui::Begin("Debug")) {
  ImGui::TextUnformatted("Hello");
  if (ImGui::Button("Reset")) { reset(); }
}
ImGui::End();
```

ImGui remembers only small things between frames, such as where a window was dragged to. That makes debug panels cheap to write and impossible to get out of sync with the game's state, which is why nearly every game engine uses it for tools.

## One frame

`ui::Overlay` has four steps, in this order:

1. `begin_frame()`: ImGui takes in the mouse and keyboard events polled since the last frame and starts a new one.
2. Panels, such as `debug_panel(...)`: the ImGui calls that describe what is on screen.
3. `end_frame()`: ImGui turns the description into lists of triangles.
4. `drawer()` is handed to `gfx::Renderer::draw_frame`, which calls it at the right moment while recording the frame, so the triangles are drawn on top of the scene.

## Controls that change things

![The debug panel with its Sun section](../images/sun-panel.png)

The "Sun" section of the debug panel is the first part of the UI that changes the game and does not only report on it. In immediate mode a control is a function call that is handed a pointer to the value it edits:

```cpp
float height = ...;
if (ImGui::SliderFloat("Height", &height, 0.0F, 89.0F)) {
  // The slider was moved this frame, and `height` holds the new value.
}
```

The slider draws itself showing the value as it is now, and if the mouse is dragging it, writes the new value back and returns true. There is no "value changed" event to subscribe to and nothing to keep in step: the value lives in the game (here, the `gfx::Sun` in `app/main.cpp`), and the panel is given it afresh each frame.

`sun_controls` in `src/ui/ui.cpp` shows the sun's direction as two angles, though the renderer wants a vector. It converts the vector to angles to show them, and converts back only on a frame when a slider moved. Converting both ways every frame would let rounding errors build up.

**A typed value is checked before it is kept.** Ctrl and click turns a slider into a box to type a number in. ImGui reads what is typed with C's own function for reading numbers, which takes "nan" and "inf" as well as digits, and its "always clamp" flag does not catch the first: clamping compares the value with the two ends of the range, and something that is not a number is neither below one nor above the other. Left alone, a "nan" typed for the sun's height would give the sun no direction, which the renderer refuses with an exception, and the game would end over a typing slip. So `number_slider` in `src/ui/ui.cpp` hands ImGui a copy of the value and keeps the copy only if it is inside the range, and every slider in the panel is one of those. The colour controls have no range to be inside, since light may be as bright as it likes, so `light_colour` keeps a typed colour only if all three numbers are finite.

The panel's other sections work the same way, each on a value that `app/main.cpp` keeps and hands to the renderer with the next frame: "Surfaces" has one slider, for how strongly every material's picture of bumps is applied ([materials.md](materials.md), "Bumps"), and "Display" has the exposure and the tone-mapping curve ([tone-mapping.md](tone-mapping.md)).

## The two backends

ImGui itself knows nothing about windows or graphics. It ships small "backends" for that, and we use two: one feeds it input from SDL3, the other draws its triangles with Vulkan.

- The SDL backend needs the `SDL_Window` and every `SDL_Event`. `airship.platform` hands both over as untyped pointers (`Window::native_handle`, `Context::set_raw_event_observer`), so SDL's types stay out of its interface.
- ImGui sees every event first, and then says whether it is using the mouse or the keyboard (`Overlay::wants_mouse`, `Overlay::wants_keyboard`). The game leaves that input alone: a click on a panel does not also turn the camera. ImGui only works that answer out in `begin_frame()`, so the main loop collects the frame's events first, calls `begin_frame()`, and only then hands the events to the game. Done the other way round, the game would be asking about the previous frame, and a click made just as the pointer reached a panel would go to both. ImGui's keyboard navigation of panels is switched off, because with it on ImGui claims the whole keyboard whenever a panel has focus.
- The Vulkan backend needs the device's handles. It is built to look Vulkan functions up at run time, like the rest of the game; `Overlay` gives it the lookup function.
- It also needs the pixel format of the image it draws to, because a Vulkan pipeline is built for one format. That format is not fixed: the window has no images at all while it has no area, and a rebuilt swapchain may choose a different one. So the renderer passes the current format with every frame, and `Overlay` builds ImGui's pipeline the first time and again whenever the format differs from the one it last built for.

## Where ImGui comes from

`cmake/ImGui.cmake` downloads a pinned commit of ImGui's docking branch and builds it as part of the project. Everything else comes from vcpkg; the comment at the top of that file says why this does not.

## Colour

ImGui's theme colours are sRGB values and it writes them to the window unconverted, but our window image expects linear values (see the Colour paragraph in `vulkan.md`). `Overlay` converts the theme to linear once at start-up so panels look as designed. Blending of see-through parts is still slightly off, which does not matter for a debug UI.
