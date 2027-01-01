# The debug panel

Drawn with [Dear ImGui](https://github.com/ocornut/imgui), wrapped by `airship.ui`. No other module includes ImGui.

![Three of the panel's pages: Time of day, Sky and Lights](../images/debug-panel-pages.png)

- **Across the top**: the last frame's time, a trace of the last few seconds, and the list of scenes.
- **Down the left**: the pages. A page with nothing in this scene is fainter.
- **The page**: controls that belong together.

A new group of dials is a page, or a heading on one (`page_list` and the `…_page` functions in `src/ui/ui.cpp`). It was once one long list of folding sections, and every new group made it longer than the screen.

## Immediate mode

ImGui keeps no objects. Every frame the code describes what is on screen, and the call that describes a control also returns whether it was used this frame:

```cpp
if (ImGui::SliderFloat("Height", &height, 0.0F, 89.0F)) {
  // Moved this frame; `height` holds the new value.
}
```

The value lives in the game (`app/main.cpp` keeps it and hands it to the renderer with the next frame), and the panel is given it afresh each frame, so the two cannot fall out of step.

`ui::Overlay` has four steps a frame: `begin_frame()`, the panels, `end_frame()`, and `drawer()`, which is handed to `gfx::Renderer::draw_frame` to draw the triangles on top of the scene.

## How the parts are made

- **A row** (`row`): the name is written first and the control takes the width that is left. The control's own ImGui name starts with `##`, which ImGui does not draw.
- **A slider** (`track`, `number_slider`): the panel draws the track itself, tinted as far as the value, then ImGui's slider over it made see-through, so that the number is not written across a block.
- **The trace** (`frame_trace`) and **a page's name** (`page_name`) are drawn by hand into the window's own list of shapes. ImGui's `PlotLines` draws one line and no limit.

Things to know:

- **A typed value is checked before it is kept.** Ctrl and click turns a slider into a box to type in, and ImGui accepts "nan", which its clamping does not catch. A "nan" for the sun's height would end the game with an exception. So `number_slider` hands ImGui a copy and keeps it only if it is inside the range, and every slider is one of those. `light_colour` keeps a typed colour only if all three numbers are finite.
- **A direction is converted back only when a slider moved** (`sky_direction`). Converting vector to angles and back every frame lets rounding build up.
- **The flying dials are the person's, not the scene's** (`ui::CameraDials`): speed, the Shift multiplier and the mouse's turn. They stay when another scene is picked, and a note does not keep them. The field of view is the scene's, and goes back when another is picked. The speed slider goes by size (`Scale::BySize`), from half a metre a second to two kilometres.

## The look

`src/ui/theme.cppm` has it as numbers: a `ui::Theme` of ten colours, two typefaces and a few sizes. `apply` in `src/ui/ui.cpp` fills ImGui's sixty-odd colour slots from the ten.

Colour says what a thing is, as on a cockpit display:

| Colour | Means |
| --- | --- |
| White | Words |
| Cyan | What can be set |
| Green | What is measured, within its limits |
| Amber | What is over a limit, and the limit itself |
| Red | What has failed. Nothing uses it yet |

The grounds are dark and nearly grey because the panel sits beside a picture whose colours are being judged. The typeface is B612, drawn for Airbus's cockpit screens (`assets/CREDITS.md`).

## Frame times

The trace is the last 240 frames (`core::Recent`): the CPU's times in white, the GPU's in green, the budget in amber. The budget is 60 frames a second (`frame_budget_milliseconds` in `app/main.cpp`), a placeholder. The "Frame" page has each pass's time on the GPU (`gfx::PassTimer`; [vulkan.md](vulkan.md), "Timing the GPU"). Those are a couple of frames old, since they are read only once the GPU has done the frame.

![The Frame page](../images/debug-panel-gpu-times.png)

## The two backends

ImGui knows nothing about windows or graphics. One backend feeds it SDL3's input, the other draws with Vulkan.

- `airship.platform` hands over the window and every event as untyped pointers (`Window::native_handle`, `Context::set_raw_event_observer`), so SDL's types stay out of its interface.
- **ImGui sees every event first**, then says whether it is using the mouse or the keyboard (`Overlay::wants_mouse`, `wants_keyboard`). It only works that out in `begin_frame()`, so the main loop collects the frame's events, calls `begin_frame()`, and only then hands the events to the game. The other way round, a click made just as the pointer reached a panel goes to both.
- ImGui's keyboard navigation is off, or it claims the whole keyboard whenever a panel has focus.
- A Vulkan pipeline is built for one pixel format, and the window's can change with a rebuilt swapchain. The renderer passes the format with every frame, and `Overlay` rebuilds ImGui's pipeline when it differs.

`cmake/ImGui.cmake` downloads a pinned commit of ImGui's docking branch; its comment says why this does not come from vcpkg.

## Colour

ImGui writes its sRGB colours to the window unconverted, and the window image expects linear values. So each theme colour is converted once (`paint`). ImGui keeps a colour as a byte, and the linear value's dark end has few steps, so the panel's ground, 28, 33, 40 in the theme, reaches the window as 28, 34, 38. The smoke test expects that.
