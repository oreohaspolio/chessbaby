[README.md](https://github.com/user-attachments/files/36625641/README.md)
# Raise-a-bot

A chess bot that starts as a baby, learns from you, and keeps sparring a little above your level.

## Setup (Linux, Mac, or Raspberry Pi; needs gcc and Python 3, nothing else)

    gcc -O2 -shared -fPIC -o libbaby.so baby.c

Optional self-test of the chess rules (should print five "ok" lines):

    gcc -O2 -DBABY_MAIN -o babytest baby.c && ./babytest

## Raise your bot

    python3 play.py mybot.json            # first run creates the bot
    python3 play.py mybot.json --black    # play black

Type moves as squares: `e2e4`, `g1f3`, `e7e8q`. Also: `hint`, `moves`, `resign`.
After every game the bot studies it and saves itself to the .json file.

## Homework (self-play while you sleep)

    python3 homework.py mybot.json --games 300 --ms 60

Learns from who won. Games get slower as the bot learns to look deeper, so
run it in chunks, or leave it overnight with a bigger --games.

## Fight another bot

    python3 arena.py mybot.json friendsbot.json --games 10 --ms 500

Full strength, colors swap each game, nobody learns. Swap .json files with a friend.

## How it works

- Knowledge = 22 learned weights (what it thinks matters) + opening memory from you.
- Sparring level (0-20) moves after every game so you score about 40%.
- Learns from your moves (taste, openings) and from results (strength).
- Everything is in the one .json file.
