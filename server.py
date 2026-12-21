"""
server.py - play your bot on a digital board in the browser.

  python3 server.py mybot.json                      # then open http://localhost:8000
  python3 server.py new.json --name Milo --owner You --lessons   # creates a new bot
  python3 server.py mybot.json --share              # let other devices on your network connect

Needs libbaby.so built (see README). Nothing else to install.
"""
import argparse
import json
import os
import random
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import engine
from brain import Brain

HERE = os.path.dirname(os.path.abspath(__file__))
lock = threading.Lock()
S = {}
BOT = None


def new_game(color):
    if color == "random":
        color = random.choice(["white", "black"])
    S.update(game=engine.Game(), you=color, over=False, result=None, last=None, note="")


def finish(result):
    if S["over"]:
        return
    S["over"], S["result"] = True, result
    old = BOT.level
    BOT.learn_from_owner_game(S["game"], S["you"] == "white", result)
    BOT.save(S["path"])
    with open(S["path"].replace(".json", "_games.txt"), "a") as fh:
        fh.write(f"{result} {S['you']} {' '.join(S['game'].moves)}\n")
    S["note"] = f"{BOT.name} studied the game. Sparring level {old:.1f} to {BOT.level:.1f}."


def your_turn():
    return S["game"].white_to_move == (S["you"] == "white")


def play(uci):
    g = S["game"]
    g.push(uci)
    S["last"] = uci
    if g.result():
        finish(g.result())


def state():
    g = S["game"]
    board = []
    for row in g.fen.split()[0].split("/"):
        cells = []
        for ch in row:
            cells += [""] * int(ch) if ch.isdigit() else [ch]
        board.append(cells)
    return dict(
        board=board, turn="white" if g.white_to_move else "black", you=S["you"],
        legal=[] if S["over"] else g.legal(), last=S["last"], check=engine.in_check(g.fen),
        result=S["result"], note=S["note"], moves=g.moves,
        bot=dict(name=BOT.name, owner=BOT.owner, level=round(BOT.level, 1), age=BOT.age,
                 depth=BOT.depth_cap(), record=BOT.record))


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/api/state":
            with lock:
                self.reply(state())
        else:
            with open(os.path.join(HERE, "board.html"), "rb") as fh:
                self.reply(fh.read(), "text/html; charset=utf-8")

    def do_POST(self):
        size = int(self.headers.get("Content-Length", 0))
        body = json.loads(self.rfile.read(size) or b"{}")
        route = self.path.rsplit("/", 1)[-1]
        extra = {}
        with lock:
            if route == "new":
                new_game(body.get("color", "white"))
            elif route == "move" and not S["over"] and your_turn() and body.get("uci") in S["game"].legal():
                play(body["uci"])
            elif route == "bot" and not S["over"] and not your_turn():
                play(BOT.choose_move(S["game"]))
            elif route == "resign":
                finish("0-1" if S["you"] == "white" else "1-0")
            elif route == "hint" and not S["over"] and your_turn():
                move, cp = BOT.best_move(S["game"])
                extra = dict(hint=move, hintEval=cp / 100)
            self.reply(dict(state(), **extra))


def main():
    global BOT
    ap = argparse.ArgumentParser()
    ap.add_argument("bot")
    ap.add_argument("--name", default="Baby")
    ap.add_argument("--owner", default="you")
    ap.add_argument("--lessons", action="store_true")
    ap.add_argument("--port", type=int, default=8000)
    ap.add_argument("--share", action="store_true", help="allow other devices on your network")
    a = ap.parse_args()
    BOT = Brain.load(a.bot) if os.path.exists(a.bot) else Brain(a.name, a.owner, lessons=a.lessons)
    S["path"] = a.bot
    new_game("white")
    host = "0.0.0.0" if a.share else "127.0.0.1"
    print(f"{BOT.name} is ready. Open http://localhost:{a.port} (Ctrl+C to stop)")
    ThreadingHTTPServer((host, a.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
