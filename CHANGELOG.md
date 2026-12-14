# Changelog

## [0.0.3](https://github.com/Alextibtab/airship-delivery/compare/v0.0.2...v0.0.3) (2026-12-14)


### Features

* **assets:** add a detailed airship made by a Blender script ([#105](https://github.com/Alextibtab/airship-delivery/issues/105)) ([ce4ab32](https://github.com/Alextibtab/airship-delivery/commit/ce4ab32f2213900ff27365ef60c693e5ee63960e))
* **demo:** add a list of test scenes and an option to start in one ([#113](https://github.com/Alextibtab/airship-delivery/issues/113)) ([7671b82](https://github.com/Alextibtab/airship-delivery/commit/7671b824fd509b9964e8ce7c7dda25dc852b80a2))
* **ui:** pick the test scene from the debug panel ([#114](https://github.com/Alextibtab/airship-delivery/issues/114)) ([155b236](https://github.com/Alextibtab/airship-delivery/commit/155b236fa6eab96989230c52ed8c3814b30c2f2f))

## [0.0.2](https://github.com/Alextibtab/airship-delivery/compare/v0.0.1...v0.0.2) (2026-12-09)


### Features

* **assets:** add a placeholder airship made by a Blender script ([#74](https://github.com/Alextibtab/airship-delivery/issues/74)) ([2c68128](https://github.com/Alextibtab/airship-delivery/commit/2c68128dcef4767be54dd77b1011baf6af9221fe))
* **assets:** load a glTF model's materials and base-colour pictures ([#72](https://github.com/Alextibtab/airship-delivery/issues/72)) ([848754b](https://github.com/Alextibtab/airship-delivery/commit/848754b64a829956e622ca5180dedec74d807afd))
* **assets:** load a glTF model's nodes ([#70](https://github.com/Alextibtab/airship-delivery/issues/70)) ([7a4a0fe](https://github.com/Alextibtab/airship-delivery/commit/7a4a0fe25a899b7d48d14e4f433595f7bf8bbc44))
* **assets:** load meshes from glTF files ([#69](https://github.com/Alextibtab/airship-delivery/issues/69)) ([bddd8e6](https://github.com/Alextibtab/airship-delivery/commit/bddd8e6857d03731d38e926e5cd6a4aab372a57d))
* draw the placeholder airship ([#77](https://github.com/Alextibtab/airship-delivery/issues/77)) ([0e9a889](https://github.com/Alextibtab/airship-delivery/commit/0e9a889101100005f4d085b86f6d38d7f1ee66c5))
* **gfx:** give the shaders the camera once per frame ([#79](https://github.com/Alextibtab/airship-delivery/issues/79)) ([f8e5bf8](https://github.com/Alextibtab/airship-delivery/commit/f8e5bf8ca6b474127d27d1eb34b26a1e493fed22))
* **gfx:** hold a model on the GPU and draw its parts ([#76](https://github.com/Alextibtab/airship-delivery/issues/76)) ([ed6106e](https://github.com/Alextibtab/airship-delivery/commit/ed6106e753b412702c9eb80e834a92e8b852e6fd))
* **gfx:** light the scene with one sun ([#81](https://github.com/Alextibtab/airship-delivery/issues/81)) ([c820ce7](https://github.com/Alextibtab/airship-delivery/commit/c820ce7a2a75752b6ace09e96e3d777691b07126))
* **ui:** adjust the sun from the debug panel ([#82](https://github.com/Alextibtab/airship-delivery/issues/82)) ([8090e30](https://github.com/Alextibtab/airship-delivery/commit/8090e3003802933cc868976892dbaf5bdc01b39b))

## 0.0.1 (2026-12-07)


### Features

* add mouse and keyboard input and fly the debug camera ([#53](https://github.com/Alextibtab/airship-delivery/issues/53)) ([bb692c8](https://github.com/Alextibtab/airship-delivery/commit/bb692c8bc5ea092dbdc2c78a8918b3c30c1cb88c))
* **assets:** load PNG images ([#55](https://github.com/Alextibtab/airship-delivery/issues/55)) ([14c9977](https://github.com/Alextibtab/airship-delivery/commit/14c9977ea5fdfa5e71bb72fd29a5e5d02e77936e))
* **core:** add build system and airship.core with a fixed timestep ([#2](https://github.com/Alextibtab/airship-delivery/issues/2)) ([c41dbae](https://github.com/Alextibtab/airship-delivery/commit/c41dbae4be4a7cf587f26d39c1a21597fad240ef))
* **gfx:** add a depth buffer ([#50](https://github.com/Alextibtab/airship-delivery/issues/50)) ([2e5a511](https://github.com/Alextibtab/airship-delivery/commit/2e5a5119f92ff5dbb5489259b9faa34a75955811))
* **gfx:** add one-off GPU commands and mip levels in images ([#58](https://github.com/Alextibtab/airship-delivery/issues/58)) ([6a34c51](https://github.com/Alextibtab/airship-delivery/commit/6a34c51a4c95e1fec77cead173e695e8c995dce8))
* **gfx:** add textures with mip levels ([#59](https://github.com/Alextibtab/airship-delivery/issues/59)) ([a5d9cf8](https://github.com/Alextibtab/airship-delivery/commit/a5d9cf87a484e5292802639d0de392ca8e6a5a06))
* **gfx:** allocate GPU memory with VMA and add a buffer type ([#45](https://github.com/Alextibtab/airship-delivery/issues/45)) ([6ac9836](https://github.com/Alextibtab/airship-delivery/commit/6ac9836f0933f7e30ad131b0d922ac64c52667c6))
* **gfx:** choose a GPU that can present to the window ([#18](https://github.com/Alextibtab/airship-delivery/issues/18)) ([aaa16bf](https://github.com/Alextibtab/airship-delivery/commit/aaa16bff3eea4eb4c6422df6b33f462e7b01365d))
* **gfx:** clear the window with Vulkan through a swapchain ([#19](https://github.com/Alextibtab/airship-delivery/issues/19)) ([c3e5f52](https://github.com/Alextibtab/airship-delivery/commit/c3e5f52a9b2e7fee4a08e83dfe680189b4b413cd))
* **gfx:** compile Slang shaders to SPIR-V at build time ([#41](https://github.com/Alextibtab/airship-delivery/issues/41)) ([a48a7b6](https://github.com/Alextibtab/airship-delivery/commit/a48a7b6bb04e768d509e2c271b512fc82a9f711c))
* **gfx:** draw a triangle with the first graphics pipeline ([#42](https://github.com/Alextibtab/airship-delivery/issues/42)) ([483bea5](https://github.com/Alextibtab/airship-delivery/commit/483bea54c1e8b0bece45d3cd8db1d3862f354e28))
* **gfx:** draw an indexed mesh from vertex and index buffers ([#46](https://github.com/Alextibtab/airship-delivery/issues/46)) ([73eb448](https://github.com/Alextibtab/airship-delivery/commit/73eb448edf8c5d19760123e4df892b9882fec2e1))
* **gfx:** draw the scene through the camera ([#49](https://github.com/Alextibtab/airship-delivery/issues/49)) ([e2fd632](https://github.com/Alextibtab/airship-delivery/commit/e2fd6320efd5a2946718b5b1b521ad2e8febb4ed))
* **gfx:** draw with a texture ([#60](https://github.com/Alextibtab/airship-delivery/issues/60)) ([568e1d2](https://github.com/Alextibtab/airship-delivery/commit/568e1d2c7d0f5b876aa8ca04cbfa7e6e886ff320))
* **gfx:** open a Vulkan device through the Vulkan-Hpp module ([#16](https://github.com/Alextibtab/airship-delivery/issues/16)) ([fed1bd2](https://github.com/Alextibtab/airship-delivery/commit/fed1bd24b983dd47ab56d7eec4610ed1ecdefc7f))
* **platform:** open an SDL3 window from a new airship-delivery executable ([#14](https://github.com/Alextibtab/airship-delivery/issues/14)) ([03f0f34](https://github.com/Alextibtab/airship-delivery/commit/03f0f3462a64a83be0141a40bc964fd8712f5247))
* **scene:** add a fly camera controller ([#52](https://github.com/Alextibtab/airship-delivery/issues/52)) ([a5e8d09](https://github.com/Alextibtab/airship-delivery/commit/a5e8d09f471abb18d89351749cb1deffc20b442d))
* **scene:** add GLM and a camera with view and projection matrices ([#48](https://github.com/Alextibtab/airship-delivery/issues/48)) ([3458ffa](https://github.com/Alextibtab/airship-delivery/commit/3458ffa18f60e0ce2f2f74185de732697e71a1c4))
* **ui:** add a Dear ImGui debug overlay ([#23](https://github.com/Alextibtab/airship-delivery/issues/23)) ([f62869c](https://github.com/Alextibtab/airship-delivery/commit/f62869c939a0767d9dce84d355f75995369d5093))
