"""
brain.py - a chess bot that starts as a baby and is raised by its owner.

TWO separate things control how it plays:

  KNOWLEDGE  (weights)  - what it has learned is good. Grows with every game.
  SPARRING LEVEL (0-20) - how hard it tries against YOU. Adjusts itself after
                          each game so you score about 40%: always a little
                          above you, never hopeless. Arena fights ignore it.

It learns in three ways:
  1. Imitation  - it copies your openings and your taste (what you chase).
  2. Results    - TD learning: positions that led to wins become "good".
                  This is what lets it eventually pass you.
  3. Homework   - self-play games (see homework.py), results learning only.

Everything it knows lives in one JSON file you can share.
"""
import json
import math
import random
from datetime import date

import engine

MEMORY_PLIES = 20          # opening moves of yours it remembers
IMITATE_RATE = 0.004       # how strongly your move choices shape its taste
TD_RATE = 0.03             # step size per game for results learning (per weight)
TD_LAMBDA = 0.7
EVAL_SCALE = 3.5           # pawns of advantage that map to ~73% win chance
TARGET_OWNER_SCORE = 0.4   # owner should score about this against the bot
MAX_DEPTH = 8


def _sigmoid(x):
    return 1.0 / (1.0 + math.exp(-max(-30.0, min(30.0, x))))


class Brain:
    def __init__(self, name="Baby", owner="you", lessons=False):
        self.name = name
        self.owner = owner
        self.born = str(date.today())
        self.age = 0                     # games played against its owner
        self.homework_games = 0          # self-play games
        self.weights = [0.0] * engine.NFEAT   # a true baby: values nothing
        if lessons:                      # optional head start: basic piece values
            self.weights[:5] = [1.0, 3.0, 3.0, 5.0, 9.0]
        self.memory = {}                 # position -> {move: times owner played it}
        self.record = {"wins": 0, "losses": 0, "draws": 0}   # bot's record vs owner
        self.level = 20.0                # sparring level, 0 (random) to 20 (all out)
        self.grad_scale = [0.0] * engine.NFEAT   # running size of each weight's gradients
        self.td_steps = 0

    # ------------------------------------------------------------ growth
    @property
    def maturity(self):
        return self.age + self.homework_games / 50

    def depth_cap(self):
        """A baby can't look far ahead; it grows into deeper search."""
        return max(1, min(MAX_DEPTH, 1 + int(self.maturity / 4)))

    # ------------------------------------------------------------ playing
    def choose_move(self, game, level=None, think_ms=500):
        """level=None uses the sparring level. Pass 19 for full-strength fights."""
        lvl = self.level if level is None else level
        legal = game.legal()

        remembered = self.memory.get(engine.position_key(game.fen), {})
        options = [(m, n) for m, n in remembered.items() if m in legal]
        if options and random.random() < min(0.8, self.age / 10):
            moves, counts = zip(*options)
            return random.choices(moves, weights=counts)[0]

        # Level 20 ("all out") behaves like 19: full depth, just a hair of noise so
        # games vary. Always ask the engine for real scores of every move: the
        # "best move only" mode reports placeholder scores for the rest.
        L = min(19, int(round(max(0, min(20, lvl)))))
        depth = self.depth_cap() if L >= 19 else min(self.depth_cap(), 1 + L // 3)
        scored = engine.search(game.fen, self.weights, depth, think_ms, all_scores=True)
        if not scored:
            return random.choice(legal)
        top = scored[0][1]
        if top >= engine.MATE - 100 or len(scored) == 1:
            return scored[0][0]
        temp = max(4.0, 300.0 * 0.8 ** L)                   # centipawns of "noise"
        weights = [math.exp((s - top) / temp) for _, s in scored]
        return random.choices([m for m, _ in scored], weights=weights)[0]

    def best_move(self, game, think_ms=1500):
        """Its honest best move (for hints and for reviewing your game)."""
        scored = engine.search(game.fen, self.weights, self.depth_cap(), think_ms)
        return scored[0] if scored else None

    # ------------------------------------------------------------ learning
    def learn_from_owner_game(self, game, owner_white, result):
        """Call once after a game against the owner is over."""
        sign = 1 if owner_white else -1
        rate = IMITATE_RATE / (1 + self.age / 50)
        for ply, move in enumerate(game.moves):
            white_moved = ply % 2 == 0
            if white_moved != owner_white:
                continue
            fen_before = game.fens[ply]
            if ply < MEMORY_PLIES:
                slot = self.memory.setdefault(engine.position_key(fen_before), {})
                slot[move] = slot.get(move, 0) + 1
            self._imitate(fen_before, move, sign, rate)

        self.learn_from_result(game, result)
        self.age += 1
        owner_score = {"1-0": 1.0, "0-1": 0.0}.get(result, 0.5)
        if not owner_white:
            owner_score = 1.0 - owner_score if result != "1/2-1/2" else 0.5
        key = "losses" if owner_score == 1.0 else "wins" if owner_score == 0.0 else "draws"
        self.record[key] += 1
        self.level = max(0.0, min(20.0, self.level + 2.0 * (owner_score - TARGET_OWNER_SCORE)))

    def _imitate(self, fen_before, chosen, sign, rate):
        """Nudge weights so the owner's move looks better than the ones skipped."""
        others = [m for m in engine.legal_moves(fen_before) if m != chosen]
        if not others:
            return
        others = random.sample(others, min(8, len(others)))
        f_chosen = engine.features(engine.after(fen_before, chosen)[0])
        f_avg = [0.0] * engine.NFEAT
        for m in others:
            for i, x in enumerate(engine.features(engine.after(fen_before, m)[0])):
                f_avg[i] += x / len(others)
        for i in range(engine.NFEAT):
            self.weights[i] += rate * sign * (f_chosen[i] - f_avg[i])

    def learn_from_result(self, game, result):
        """TD(lambda): pull every calm position's value toward what happened next."""
        if result not in ("1-0", "0-1", "1/2-1/2"):
            return
        target = {"1-0": 1.0, "0-1": 0.0}.get(result, 0.5)
        feats = [engine.features(fen)
                 for fen, noisy in zip(game.fens[1:], game.noisy) if not noisy]
        if len(feats) < 2:
            return
        vals = [_sigmoid(sum(w * x for w, x in zip(self.weights, f)) / EVAL_SCALE)
                for f in feats]
        returns = [0.0] * len(feats)
        returns[-1] = target
        for t in range(len(feats) - 2, -1, -1):
            returns[t] = (1 - TD_LAMBDA) * vals[t + 1] + TD_LAMBDA * returns[t + 1]
        grad = [0.0] * engine.NFEAT
        for f, v, g in zip(feats, vals, returns):
            scale = (g - v) * v * (1 - v) / EVAL_SCALE
            for i in range(engine.NFEAT):
                grad[i] += scale * f[i]
        # Normalize each weight's step by its typical gradient size (RMS), so rare
        # features like knights learn as fast as common ones like pawns.
        n = min(self.td_steps, 100)
        rate = TD_RATE / math.sqrt(1 + self.td_steps / 100)   # settles down as it matures
        for i in range(engine.NFEAT):
            g = grad[i] / len(feats)
            self.grad_scale[i] = (self.grad_scale[i] * n + g * g) / (n + 1)
            step = rate * g / (math.sqrt(self.grad_scale[i]) + 1e-9)
            self.weights[i] = max(-20.0, min(20.0, self.weights[i] + step))
        self.td_steps += 1

    # ------------------------------------------------------------ profile
    def describe(self):
        rec = self.record
        lines = [
            f"{self.name} - raised by {self.owner}, born {self.born}",
            f"Age {self.age} games with you, {self.homework_games} homework games",
            f"Record vs you: {rec['wins']}W {rec['losses']}L {rec['draws']}D",
            f"Sparring level {self.level:.1f}/20, looks {self.depth_cap()} moves ahead at full effort",
            f"Remembers {len(self.memory)} opening positions from you",
            "What it values (pawns):",
        ]
        ranked = sorted(zip(engine.FEATURES, self.weights), key=lambda x: -abs(x[1]))
        for name, w in ranked[:8]:
            lines.append(f"  {name:15s}{w:+6.2f}")
        return "\n".join(lines)

    # ------------------------------------------------------------ saving
    def save(self, path):
        data = dict(self.__dict__, features=engine.FEATURES)
        with open(path, "w") as fh:
            json.dump(data, fh, indent=1)

    @classmethod
    def load(cls, path):
        with open(path) as fh:
            data = json.load(fh)
        if data.pop("features", engine.FEATURES) != engine.FEATURES:
            raise ValueError("this bot was saved with a different engine version")
        b = cls()
        b.__dict__.update(data)
        return b
