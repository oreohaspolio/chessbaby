"""
homework.py - let your bot study overnight by playing itself.

  python3 homework.py mybot.json --games 100 --ms 100

It learns from who won (results learning only, never from its own moves as if
they were good). It plays a little loosely on purpose so games differ.
The bot grows a bit with each homework game, but much slower than from
games against you, so raising it yourself still matters.
"""
import argparse
import time

import engine
from brain import Brain

MAX_PLIES = 160


def play_self(bot, ms, level):
    game = engine.Game()
    while game.result() is None and len(game.moves) < MAX_PLIES:
        game.push(bot.choose_move(game, level=level, think_ms=ms))
    return game, game.result()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bot")
    ap.add_argument("--games", type=int, default=50)
    ap.add_argument("--ms", type=int, default=100, help="thinking time per move")
    ap.add_argument("--level", type=float, default=16, help="looseness: lower = more random")
    args = ap.parse_args()

    bot = Brain.load(args.bot)
    start = time.time()
    decisive = 0
    for g in range(1, args.games + 1):
        game, result = play_self(bot, args.ms, args.level)
        bot.homework_games += 1
        if result in ("1-0", "0-1"):
            decisive += 1
        bot.learn_from_result(game, result)   # unfinished games (None) teach nothing
        if g % 10 == 0 or g == args.games:
            bot.save(args.bot)
            print(f"game {g}/{args.games}  decisive {decisive}  "
                  f"elapsed {time.time() - start:.0f}s", flush=True)
    bot.save(args.bot)
    print("\n" + bot.describe())


if __name__ == "__main__":
    main()
