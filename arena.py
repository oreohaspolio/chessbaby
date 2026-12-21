"""
arena.py - make two raised bots fight.

  python3 arena.py mybot.json friendsbot.json --games 10 --ms 500

Bots swap colors every game and play at full strength (the sparring level only
applies when playing their owner). Arena games teach them nothing, so each bot
stays purely what its owner made it.
"""
import argparse

import engine
from brain import Brain

MAX_PLIES = 200


def fight(white, black, ms):
    game = engine.Game()
    while game.result() is None and len(game.moves) < MAX_PLIES:
        bot = white if game.white_to_move else black
        game.push(bot.choose_move(game, level=19, think_ms=ms))
    return game, game.result() or "1/2-1/2"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bot_a")
    ap.add_argument("bot_b")
    ap.add_argument("--games", type=int, default=6)
    ap.add_argument("--ms", type=int, default=500)
    args = ap.parse_args()

    a, b = Brain.load(args.bot_a), Brain.load(args.bot_b)
    print(a.describe(), "\n\n", b.describe(), "\n", sep="")
    score = {a.name: 0.0, b.name: 0.0}
    if a.name == b.name:
        a.name, b.name = a.name + " (A)", b.name + " (B)"
        score = {a.name: 0.0, b.name: 0.0}

    with open("arena_games.txt", "a") as log:
        for g in range(args.games):
            white, black = (a, b) if g % 2 == 0 else (b, a)
            game, result = fight(white, black, args.ms)
            if result == "1-0":
                score[white.name] += 1
            elif result == "0-1":
                score[black.name] += 1
            else:
                score[white.name] += 0.5
                score[black.name] += 0.5
            print(f"Game {g + 1}: {white.name} (W) vs {black.name} (B): {result} "
                  f"in {len(game.moves)} plies")
            log.write(f"{white.name} vs {black.name} {result} {' '.join(game.moves)}\n")
    print("\nFinal score:", score)


if __name__ == "__main__":
    main()
