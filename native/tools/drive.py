"""Drive Tekken 8 for native reader tests: keys go to the game window (tools/t8.py helpers),
results are read from the native log (Logs/native.log in the Reloaded mod folder).

  python drive.py boot                 Enter through the intro to the main menu (Esc on News)
  python drive.py keys down down enter key names as in t8.py; wait2 = pause 2 s
  python drive.py log [n]              last n log lines
"""
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import t8  # noqa: E402

LOG = r"C:\Reloaded-II\Mods\tekken8.access.native\Logs\native.log"


def lines():
    try:
        with open(LOG, encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError:
        return []


def says(new):
    return [l.split("say: ", 1)[1] for l in new if "say: " in l]


def boot(timeout=180):
    t8.refocus()
    start = len(lines())
    end = time.time() + timeout
    while time.time() < end:
        new = lines()[start:]
        spoken = says(new)
        if any("reading WBP_UI_MainMenu_Menu_List_C:play_hover" in l for l in new) and spoken:
            print("main menu:", spoken[-1])
            return True
        key = "esc" if spoken and spoken[-1].startswith("Information") else "enter"
        t8.press(key, after=2.5)
    print("no main menu")
    return False


def keys(names):
    before = len(lines())
    for name in names:
        if name.startswith("wait"):
            time.sleep(float(name[4:] or 1))
            continue
        mark = len(lines())
        t0 = time.time()
        t8.press(name, hold=0.06, after=0.0)
        got = []
        while time.time() - t0 < 1.5:
            got = says(lines()[mark:])
            if got:
                time.sleep(0.25)  # let a follow-up line in
                got = says(lines()[mark:])
                break
            time.sleep(0.01)
        print(f"{name:6} {('%4d ms' % ((time.time() - t0) * 1000 - (250 if got else 0))) if got else ' none  '}  "
              + " | ".join(got))
        time.sleep(0.5)
    rest = [l for l in lines()[before:] if "say: " not in l]
    if rest:
        print("-- log:")
        print("\n".join(rest[-15:]))


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "log"
    if cmd == "boot":
        boot()
    elif cmd == "keys":
        keys(sys.argv[2:])
    else:
        n = int(sys.argv[2]) if len(sys.argv) > 2 else 30
        print("\n".join(lines()[-n:]))
