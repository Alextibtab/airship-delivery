# Known faults

Faults that have been seen and are not yet fixed. Each has an issue, and one that has been looked into properly has a report: a PDF of its day with pictures and measurements, kept under [`docs/reports`](https://github.com/Alextibtab/airship-delivery/tree/main/docs/reports).

| Fault | Seen as | Where it is written up |
|---|---|---|
| Shadow edges are noisy while a shadow moves | The soft edge of a shadow is clean when nothing moves. While the shadow moves it is toothed and grainy, and the teeth change every frame. | [Issue 302](https://github.com/Alextibtab/airship-delivery/issues/302), with a report measured from a recording of 977 frames. Three cures have been tried and set aside; they are listed in the [shadows note](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/shadows.md). |

## Reporting one

In the game, the debug panel can save a note of exactly what is on screen: the scene, the camera and every dial, with a title and a few words on what is wrong. It can also record a view in motion. The game can be started again from either, which is how a fault is found a second time and how a fix is checked against it. (This arrives with [issues 291, 292 and 298](https://github.com/Alextibtab/airship-delivery/milestone/5); until they are merged, an [issue](https://github.com/Alextibtab/airship-delivery/issues/new/choose) with a screenshot and the scene's name does the job.)
