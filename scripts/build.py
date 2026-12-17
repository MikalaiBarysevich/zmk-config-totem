"""Build the pinned TOTEM matrix from a separate west workspace."""
from pathlib import Path
import shlex
import shutil
import subprocess

import yaml


def verify_config(shield, build):
    """Reject silent Kconfig regressions before publishing UF2s."""
    config = set((build / "zephyr/.config").read_text().splitlines())
    required = {"CONFIG_SETTINGS_NVS=y"}
    forbidden = {"CONFIG_TOTEM_REGOUT0_3V3=y"}
    if shield == "settings_reset":
        required.add("CONFIG_ZMK_SETTINGS_RESET_ON_START=y")
    else:
        forbidden.update({"CONFIG_ZMK_SETTINGS_RESET_ON_START=y", "CONFIG_ZMK_BLE_CLEAR_BONDS_ON_START=y"})
        required.update({"CONFIG_ZMK_SPLIT=y", "CONFIG_ZMK_SLEEP=y", "CONFIG_ZMK_IDLE_SLEEP_TIMEOUT=900000"})
        if shield == "totem_dongle":
            required.update({
                "CONFIG_ZMK_SPLIT_ROLE_CENTRAL=y", "CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS=2",
                "CONFIG_USB_HID_BOOT_PROTOCOL=y", "CONFIG_ZMK_POINTING=y", "CONFIG_ZMK_STUDIO=y",
                "CONFIG_TOTEM_USB_BATTERY_HID=y", "CONFIG_USB_HID_DEVICE_COUNT=2",
            })
            forbidden.add("CONFIG_USB_DEVICE_SOF=y")
        else:
            required.update({"CONFIG_TOTEM_QSPI_OFF=y", "CONFIG_TOTEM_SPLIT_SLEEP_NOTICE=y"})
            forbidden.add("CONFIG_ZMK_SPLIT_ROLE_CENTRAL=y")
    if required - config or forbidden & config:
        raise SystemExit(f"{shield}: missing {required - config}, unexpected {forbidden & config}")


repo = Path(__file__).resolve().parents[1]
out = Path("firmware")
out.mkdir(exist_ok=True)
for role in yaml.safe_load((repo / "build.yaml").read_text())["include"]:
    shield = role["shield"]
    build = Path("build") / shield
    subprocess.run([
        "west", "build", "-s", "zmk/app", "-d", str(build), "-b", role["board"],
        "--", f"-DSHIELD={shield}", f"-DZMK_CONFIG={repo}/config",
        f"-DZMK_EXTRA_MODULES={repo}", *shlex.split(role["cmake-args"]),
    ], check=True)
    verify_config(shield, build)
    shutil.copyfile(build / "zephyr/zmk.uf2", out / (role["artifact-name"] + ".uf2"))
