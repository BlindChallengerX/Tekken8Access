"""Deploy the native reader into the shared Reloaded II install and register Tekken 8 there.

  python deploy.py            copy the built DLL, prism.dll and ModConfig.json; add the app entry
  python deploy.py ue4ss-off  also move UE4SS's dwmapi.dll aside (Lua mod off) for a native-only test
  python deploy.py ue4ss-on   put dwmapi.dll back (Lua mod on again)

Adds files only; the other games' Reloaded entries are not touched. The game must be closed.
"""
import json
import os
import shutil
import sys

RELOADED = r"C:\Reloaded-II"
MOD_ID = "tekken8.access.native"
APP_ID = "polaris-win64-shipping.exe"
GAME_BIN = r"C:\Program Files (x86)\Steam\steamapps\common\TEKKEN 8\Polaris\Binaries\Win64"
HERE = os.path.dirname(os.path.abspath(__file__))
NATIVE = os.path.dirname(HERE)
DLL = os.path.join(NATIVE, "build", "Release", "Tekken8Access.Native.dll")
PRISM = os.path.join(NATIVE, "..", "third_party", "prism", "prism.dll")

MOD_CONFIG = {
    "ModId": MOD_ID,
    "ModName": "Tekken 8 Access (native)",
    "ModAuthor": "BlindChallengerX",
    "ModVersion": "0.1.0",
    "ModDescription": "Screen reader accessibility for TEKKEN 8. Engine layer adapted from Sparking Instinct by Buu420.",
    "ModDll": "",
    "ModNativeDll32": "",
    "ModNativeDll64": "Tekken8Access.Native.dll",
    "SupportedAppId": [APP_ID],
    "IsUniversalMod": False,
    "ModDependencies": [],
    "OptionalDependencies": [],
    "ProjectUrl": "https://github.com/BlindChallengerX/Tekken8Access",
}

APP_CONFIG = {
    "AppId": APP_ID,
    "AppName": "TEKKEN 8",
    "AppLocation": os.path.join(GAME_BIN, "Polaris-Win64-Shipping.exe"),
    "AppArguments": None,
    "AppIcon": "Icon.png",
    "AutoInject": False,
    "EnabledMods": [MOD_ID],
    "WorkingDirectory": GAME_BIN,
    "PluginData": {},
    "SortedMods": [],
    "PreserveDisabledModOrder": True,
    "DontInject": False,
    "IsMsStore": False,
}


def game_running():
    out = os.popen('tasklist /FI "IMAGENAME eq Polaris-Win64-Shipping.exe" /NH').read()
    return "Polaris-Win64-Shipping.exe" in out


def deploy():
    mod_dir = os.path.join(RELOADED, "Mods", MOD_ID)
    os.makedirs(mod_dir, exist_ok=True)
    shutil.copy2(DLL, mod_dir)
    shutil.copy2(PRISM, mod_dir)
    with open(os.path.join(mod_dir, "ModConfig.json"), "w", encoding="utf-8") as f:
        json.dump(MOD_CONFIG, f, indent=2)
    app_dir = os.path.join(RELOADED, "Apps", APP_ID)
    app_file = os.path.join(app_dir, "AppConfig.json")
    if os.path.exists(app_file):
        with open(app_file, encoding="utf-8-sig") as f:
            app = json.load(f)
        if MOD_ID not in app.get("EnabledMods", []):
            app.setdefault("EnabledMods", []).append(MOD_ID)
    else:
        os.makedirs(app_dir, exist_ok=True)
        app = APP_CONFIG
    with open(app_file, "w", encoding="utf-8") as f:
        json.dump(app, f, indent=2)
    print("deployed to", mod_dir)


def ue4ss(on):
    live, aside = os.path.join(GAME_BIN, "dwmapi.dll"), os.path.join(GAME_BIN, "dwmapi.dll.native-test")
    if on and os.path.exists(aside) and not os.path.exists(live):
        os.replace(aside, live)
        print("UE4SS on (Lua mod loads)")
    elif not on and os.path.exists(live):
        os.replace(live, aside)
        print("UE4SS off (dwmapi.dll moved aside)")
    else:
        print("UE4SS already", "on" if on else "off")


if __name__ == "__main__":
    if game_running():
        sys.exit("close Tekken 8 first")
    arg = sys.argv[1] if len(sys.argv) > 1 else ""
    if arg == "ue4ss-on":
        ue4ss(True)
    else:
        deploy()
        if arg == "ue4ss-off":
            ue4ss(False)
