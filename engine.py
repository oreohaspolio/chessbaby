"""
engine.py - talks to the C engine (libbaby.so) and tracks a game.

Build the library first:  gcc -O2 -shared -fPIC -o libbaby.so baby.c
No other dependencies. Positions are FEN strings, moves are UCI ("e2e4",
"e7e8q"), which is also exactly what the physical board will produce.
"""
import ctypes
import os

_here = os.path.dirname(os.path.abspath(__file__))
_lib = ctypes.CDLL(os.path.join(_here, "libbaby.so"))

_lib.baby_nfeatures.restype = ctypes.c_int
_lib.baby_feature_name.restype = ctypes.c_char_p
_lib.baby_feature_name.argtypes = [ctypes.c_int]
_lib.baby_features.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_double)]
_lib.baby_legal.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
_lib.baby_after.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]
_lib.baby_status.argtypes = [ctypes.c_char_p]
_lib.baby_search.argtypes = [
    ctypes.c_char_p, ctypes.POINTER(ctypes.c_double), ctypes.c_int, ctypes.c_int,
    ctypes.c_int, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int), ctypes.c_int]
_lib.baby_perft.restype = ctypes.c_longlong
_lib.baby_perft.argtypes = [ctypes.c_char_p, ctypes.c_int]

START = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
NFEAT = _lib.baby_nfeatures()
FEATURES = [_lib.baby_feature_name(i).decode() for i in range(NFEAT)]
MATE = 100000


def features(fen):
    """22 numbers describing the position, from white's point of view."""
    arr = (ctypes.c_double * NFEAT)()
    if not _lib.baby_features(fen.encode(), arr):
        raise ValueError("bad FEN: " + fen)
    return list(arr)


def legal_moves(fen):
    buf = ctypes.create_string_buffer(4096)
    _lib.baby_legal(fen.encode(), buf, 4096)
    return buf.value.decode().split()


def after(fen, uci):
    """Play a move. Returns (new_fen, was_capture_or_promotion)."""
    out = ctypes.create_string_buffer(128)
    r = _lib.baby_after(fen.encode(), uci.encode(), out)
    if r == 0:
        raise ValueError(f"illegal move {uci} in {fen}")
    return out.value.decode(), r == 2


def status(fen):
    """0 playing, 1 checkmate, 2 stalemate, 3 insufficient material, 4 fifty-move."""
    return _lib.baby_status(fen.encode())


def search(fen, weights, depth, time_ms=1000, all_scores=False):
    """Returns [(uci, centipawns), ...] best first, scores for the side to move."""
    w = (ctypes.c_double * NFEAT)(*weights)
    moves = ctypes.create_string_buffer(4096)
    scores = (ctypes.c_int * 256)()
    n = _lib.baby_search(fen.encode(), w, depth, time_ms, 1 if all_scores else 0,
                         moves, scores, 256)
    return list(zip(moves.value.decode().split(), scores[:max(n, 0)]))


def perft(fen, depth):
    return _lib.baby_perft(fen.encode(), depth)


def position_key(fen):
    """FEN without the move counters, for repetition and opening memory."""
    return " ".join(fen.split()[:4])


class Game:
    def __init__(self, fen=START):
        self.fen = fen
        self.moves = []          # UCI strings
        self.fens = [fen]        # position after each move (fens[0] = start)
        self.noisy = []          # was each move a capture or promotion?
        self._seen = {position_key(fen): 1}

    @property
    def white_to_move(self):
        return self.fen.split()[1] == "w"

    def legal(self):
        return legal_moves(self.fen)

    def push(self, uci):
        self.fen, noisy = after(self.fen, uci)
        self.moves.append(uci)
        self.fens.append(self.fen)
        self.noisy.append(noisy)
        k = position_key(self.fen)
        self._seen[k] = self._seen.get(k, 0) + 1

    def result(self):
        """'1-0', '0-1', '1/2-1/2' or None while the game is still going."""
        s = status(self.fen)
        if s == 1:
            return "0-1" if self.white_to_move else "1-0"
        if s in (2, 3, 4) or self._seen[position_key(self.fen)] >= 3:
            return "1/2-1/2"
        return None


def show(fen):
    """Plain-text board."""
    rows = fen.split()[0].split("/")
    lines = []
    for i, row in enumerate(rows):
        cells = []
        for ch in row:
            cells.extend("." * int(ch) if ch.isdigit() else ch)
        lines.append(f"{8 - i}  " + " ".join(cells))
    lines.append("\n   a b c d e f g h")
    return "\n".join(lines)
