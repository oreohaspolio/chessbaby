"""
play.py - raise your bot by playing it.

  python3 play.py mybot.json            # creates the bot if the file doesn't exist
  python3 play.py mybot.json --black    # you play black

Moves are typed as squares: e2e4, g1f3, e7e8q (promotion letter optional, queen
by default). That is exactly what the physical board will send later.
Commands: hint (bot's honest best move), moves (list legal moves), resign.
"""
import os
import sys

import engine
from brain import Brain


def ask_move(game):
    while True:
        text = input("\nYour move: ").strip().lower()
        if text == "resign":
            return None
        if text == "moves":
            print(" ".join(game.legal()))
        elif text == "hint":
            hint = BOT.best_move(game)
            print(f"Bot would play {hint[0]}  (eval {hint[1] / 100:+.2f} for the side to move)")
        elif text in game.legal() or text + "q" in game.legal():
            return text
        else:
            print("Not a legal move. Type 'moves' to see them.")


def main():
    global BOT
    path = sys.argv[1] if len(sys.argv) > 1 else "mybot.json"
    owner_white = "--black" not in sys.argv

    if os.path.exists(path):
        BOT = Brain.load(path)
    else:
        name = input("Name your new bot: ").strip() or "Baby"
        owner = input("Your name: ").strip() or "you"
        lessons = input("Teach it basic piece values first? (y/n, n = pure baby): ").strip().lower() == "y"
        BOT = Brain(name, owner, lessons=lessons)
        print(f"\n{name} is born. It knows the rules and nothing else.")
    print("\n" + BOT.describe() + "\n")

    game = engine.Game()
    resigned = False
    while game.result() is None:
        print(engine.show(game.fen))
        if game.white_to_move == owner_white:
            move = ask_move(game)
            if move is None:
                resigned = True
                break
        else:
            move = BOT.choose_move(game)
            print(f"\n{BOT.name} plays {move}")
        game.push(move if move in game.legal() else move + "q")

    result = ("0-1" if owner_white else "1-0") if resigned else game.result()
    print(engine.show(game.fen), "\nResult:", result)

    old_level = BOT.level
    BOT.learn_from_owner_game(game, owner_white, result)
    BOT.save(path)
    with open(path.replace(".json", "_games.txt"), "a") as fh:
        fh.write(f"{result} {'white' if owner_white else 'black'} {' '.join(game.moves)}\n")
    print(f"\n{BOT.name} studied the game. Sparring level {old_level:.1f} -> {BOT.level:.1f}\n")
    print(BOT.describe())


if __name__ == "__main__":
    main()
