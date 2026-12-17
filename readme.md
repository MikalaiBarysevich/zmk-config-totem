<picture>
  <source media="(prefers-color-scheme: dark)" srcset="/docs/images/TOTEM_logo_dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="/docs/images/TOTEM_logo_bright.svg">
  <img alt="TOTEM logo font" src="/docs/images/TOTEM_logo_bright.svg">
</picture>

# ZMK CONFIG FOR THE TOTEM SPLIT KEYBOARD

[Here](https://github.com/GEIGEIGEIST/totem) you can find the hardware files and build guide.\
[Here](https://github.com/GEIGEIGEIST/qmk-config-totem) you can find the QMK config for the TOTEM.

TOTEM is a 38 key column-staggered split keyboard running [ZMK](https://zmk.dev/) or [QMK](https://docs.qmk.fm/). It's meant to be used with a SEEED XIAO BLE or RP2040.


![TOTEM layout](/docs/images/TOTEM_layout.svg)



## Genuine XIAO nRF52840: dongle and two peripherals

The `firmware` artifact contains `dongle-genuine.uf2`, `left-periph-genuine.uf2`
and `right-periph-genuine.uf2`. Double-tap reset on each board and copy only
its matching image. `settings-reset-genuine.uf2` erases settings and is not
part of a normal update. The pre-migration tag is `totem-v0.3.0-usb3070`.

The standalone [west manifest](config/west.yml) locks ZMK, Zephyr and all
selected modules by commit. The [workflow](.github/workflows/build.yml) pins
the toolchain image by digest and actions by commit. Use a separate west
workspace: `zephyr/` in this repository is the TOTEM module, not the RTOS.
When updating, review both upstream manifests, refresh the exact revisions
and build all [four targets](build.yaml) before testing on hardware.
