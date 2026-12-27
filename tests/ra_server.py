"""A pretend RetroAchievements server for the tests, on this computer only (127.0.0.1).

It invents a small set of achievements; none of them exists on the real site and nothing reaches it.
Usage: ra_server.py <file for the port number> [game]
"game" gives conditions about the memory of the real game instead of the pretend console of ra_test.
"""
import json
import struct
import sys
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

GAME = len(sys.argv) > 2 and sys.argv[2] == "game"
# (id, title, description, points, condition)
if GAME:
    # The hero's object exists only once a level has been loaded by the game itself; then one and three seconds later.
    HERO = "0xXca468c>0"
    LIST = [(9001, "Already there", "Unlocked before.", 5, "0xH0000=999"),
            (9002, "First steps", "Enter a level of the game.", 10, HERO),
            (9003, "Still standing", "Stay in the level for a second.", 25, HERO + ".60."),
            (9004, "A long title that does not fit on one line of the card", "And a description that needs more than one line, to see that nothing runs over the edge.", 50, HERO + ".180."),
            (9005, "Far away", "Something that does not happen in the test.", 10, "M:" + HERO + ".90000.")]
else:
    LIST = [(9001, "First", "Unlocked before.", 5, "0xH0000=1"),
            (9002, "Second", "The number at 4 is three.", 10, "0xH0004=3"),
            (9003, "Third", "Ten of them.", 20, "M:0xH0008>=10"),
            (9004, "Fourth", "The number at 12 is one.", 5, "0xH000c=1")]
state = {}


def reset():
    state.update(offline=0, expired=0, unknown=0, unlocked={9001: 1700000000}, log=[])


reset()


def png(seed):
    size = 64
    rows = b"".join(b"\0" + b"".join(bytes(((x * 4 + seed * 70) % 256, (y * 3 + seed * 40) % 256, 200 - seed * 30 % 200)) for x in range(size)) for y in range(size))
    chunk = lambda name, data: struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


class Server(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def answer(self, value, status=200, kind="application/json"):
        body = value if isinstance(value, bytes) else json.dumps(value).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/control":
            q = url.query
            if q == "log":
                return self.answer("".join(state["log"]).encode(), kind="text/plain")
            if q == "reset":
                reset()
            elif q == "clear":
                state["log"] = []
            else:
                name, value = q.split("=")
                state[name] = int(value)
            return self.answer({})
        if state["offline"]:
            return self.answer(b"", 503)
        if url.path.startswith(("/Badge/", "/Images/")):
            return self.answer(png(int("".join(c for c in url.path if c.isdigit())[-2:])), kind="image/png")
        self.dorequest(url.query)

    def do_POST(self):
        self.dorequest(self.rfile.read(int(self.headers.get("Content-Length", 0))).decode())

    def dorequest(self, text):
        if state["offline"]:
            return self.answer(b"", 503)
        q = {k: v[0] for k, v in parse_qs(text).items()}
        shown = text if "&p=" not in text else text.split("&p=")[0] + "&p=(hidden)"
        state["log"].append(shown + "\nUA=" + self.headers.get("User-Agent", "") + "\n")
        r = q.get("r")
        if r == "gameid":
            return self.answer({"Success": True, "GameID": 0 if state["unknown"] else 77})
        if r == "login2" and "p" in q:
            if q["p"] != "test-pass":
                return self.answer({"Success": False, "Status": 401, "Code": "invalid_credentials", "Error": "Invalid user/password combination. Please try again."}, 401)
        elif q.get("t") != "token-1" or state["expired"]:
            return self.answer({"Success": False, "Status": 401, "Code": "expired_token", "Error": "The access token has expired. Please log in again."}, 401)
        if r == "login2":
            return self.answer({"Success": True, "User": "Tester", "Token": "token-1", "Score": 100, "SoftcoreScore": 50, "Messages": 0})
        if r == "achievementsets":
            if state["unknown"]:
                return self.answer({"Success": False, "Status": 404, "Code": "not_found", "Error": "Unknown game"}, 404)
            base = "http://" + self.headers["Host"]
            rows = [{"ID": i, "Title": t, "Description": d, "Flags": 3, "Points": p, "MemAddr": m, "Author": "Test", "BadgeName": f"{i % 100:05}",
                     "BadgeURL": f"{base}/Badge/{i % 100:05}.png", "BadgeLockedURL": f"{base}/Badge/{i % 100:05}_lock.png", "Created": 1, "Modified": 1} for i, t, d, p, m in LIST]
            if not GAME:
                rows.append({"ID": 101000001, "Title": "Warning: Unknown Emulator", "Description": "This program is not known.", "Flags": 3, "Points": 0, "MemAddr": "1=1.300.",
                             "Author": "", "BadgeName": "00000", "Created": 1, "Modified": 1})
            return self.answer({"Success": True, "GameId": 77, "Title": "Test Game", "ConsoleId": 21, "ImageIconUrl": base + "/Images/000001.png", "RichPresenceGameId": 77, "RichPresencePatch": "",
                                "Sets": [{"AchievementSetId": 1, "GameId": 77, "Title": None, "Type": "core", "ImageIconUrl": base + "/Images/000001.png", "Achievements": rows,
                                          "Leaderboards": [{"ID": 1, "Title": "Board", "Description": "", "Mem": "STA:0xH0004=3::CAN:0=1::SUB:0xH0004=3::VAL:0xH0004", "Format": "VALUE"}]}]})
        if r == "startsession":
            return self.answer({"Success": True, "Unlocks": [{"ID": i, "When": w} for i, w in state["unlocked"].items()], "HardcoreUnlocks": [], "ServerNow": int(time.time())})
        if r == "unlocks":
            return self.answer({"Success": True, "UserUnlocks": [] if q["h"] == "1" else list(state["unlocked"])})
        if r == "awardachievement":
            state["unlocked"][int(q["a"])] = int(time.time())
            return self.answer({"Success": True, "AchievementID": int(q["a"]), "Score": 100, "SoftcoreScore": 60, "AchievementsRemaining": len(LIST) - len(state["unlocked"])})
        self.answer({"Success": True})


server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
with open(sys.argv[1], "w") as f:
    f.write(str(server.server_port))
server.serve_forever()
