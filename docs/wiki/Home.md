# Airship Delivery

A 3D game in the making: C++26 with named modules, drawn with Vulkan, built for Linux and Windows. The working idea is flying a cargo airship round an archipelago of islands and delivering packages. That idea is a draft and not a decision.

![The day-and-night test scene](https://raw.githubusercontent.com/Alextibtab/airship-delivery/main/docs/images/day-and-night.png)

**There is no game to play yet.** What exists is a renderer and the tools round it, shown in a set of small test scenes. What is built and what comes next is on [[Where the project stands]].

## Start here

- [[Building and running]]: what you need, and the three commands.
- [[Looking around]]: the camera, the test scenes, the debug panel and the command line.
- [[How it is drawn]]: a guide to the notes that explain the renderer, one idea at a time.
- [[Known faults]]: what is wrong and known to be, and where each is written up.
- [[Where the project stands]]: milestones, and what has not been decided.

## How this is being made

Every change goes through a small pull request that says what changed, why, how it was tested and what to look at. The first time a Vulkan or C++26 technique appears it is explained, in a comment or in a note under [`docs/notes`](https://github.com/Alextibtab/airship-delivery/tree/main/docs/notes). The plan, with the reasons for its choices, is [`docs/PLAN.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/PLAN.md).
