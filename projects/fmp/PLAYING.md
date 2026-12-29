# Playing Full Metal Planète

A short reference for the release build of this repository: what the program lets you do, and which key or button does
it. It is not the game's manual. To build, install and quit the game: [`recreate/README.md`](recreate/README.md),
"Play it".

## The idea

Up to four sides, human or computer in any mix, each land an astronef on a hex map. A side's units bring ore back to
the astronef, fight, and leave with it. When the game ends, a side scores **2 for each ore and 1 for each unit** aboard
the astronefs it flew home. What stays on the planet counts for nothing.

## How a game runs

| Round | What happens | Action points |
|---|---|---|
| 1 | Land the astronef | – |
| 2 | Set units down around it, free of charge | – |
| 3 | First normal turn | 5 |
| 4 | | 10 |
| 5 to 25 | | 15 |
| 21 | Each side secretly chooses: leave now, or stay to the end | |
| 25 | Last turn: an astronef that has not paid for its take-off is lost | |

- **Saving points:** unspent points carry over in lots of 5, up to 10.
- **More astronefs:** each one captured adds 5 points a turn.
- **Time:** a human's turn is also limited by the clock, set before the game (1 to 9 minutes).

| Action | Points |
|---|---|
| Move one hex | 1 |
| Load or unload one item; enter or leave an astronef | 1 |
| Capture a unit | 1 |
| Fire (always two units together) | 2 |
| Rebuild a turret on a captured astronef | 2 |
| Take off | 1, plus 1 for each turret lost |

## The tide

The tide changes from round to round and decides what two kinds of hex are:

| Hex | Low | Normal | High |
|---|---|---|---|
| Swamp | land | land | water |
| Reef | land | water | water |

A land unit on water, or a boat or barge on land, is stuck until the tide suits it again: it can do nothing, and can
still be shot or captured. A side with a working weather hen can look at the coming tide (M); each further hen shows one
round more.

## The units

| Unit | Moves on | What it is for |
|---|---|---|
| Tank | land, mountains | fires 2 hexes away, 3 from a mountain |
| Super tank | land, not mountains | fires 3 hexes away |
| Boat | water | fires 2 hexes away |
| Turret | fixed, three to an astronef | fires 2 hexes away |
| Crab | land | carries 2 items |
| Barge | water, two hexes long | carries 4 items; the only carrier for a crab or a hen, which take 2 places each |
| Weather hen | land | turns an ore into a tank, a crab or a pontoon; shows the tides |
| Pontoon | carried | makes a water hex passable by land; needs land, or a pontoon that reaches it, beside it |

Tanks, boats, super tanks and turrets have two shots a turn each.

## Fighting

- **Firing** takes two armed units of one side, both in range. It destroys whatever is on the hex, except an astronef.
- **Fire zones:** a hex that two armed enemies of the same side can reach is closed to your units, and those caught in
  one are frozen. The free-a-unit command moves such a unit one hex, to a safe one.
- **Attacking into a zone:** the second unit to fire may step into it when the shot removes the zone.
- **Capturing** takes two armed units touching the target, with none of the three in an enemy fire zone.
- **An astronef** falls once its three turrets are destroyed and an armed enemy unit drives in. Its new owner commands
  its units too.
- **Mountains:** two of your tanks left on neighbouring mountains cost you 5 points in your next turn.

## Controls

The left button selects and confirms, the right button is the alternative action. Return or Enter stands for the left
button, Tab for the right one, and the arrow keys move the pointer.

**To move a unit:** click on it, trace the route with the pointer, then click on the last hex. A **left** click puts the
unit there at once; a **right** click shows it travelling. Backspace takes back a step, Esc drops the unit.

### Commands

Each has a function key, the same number on the keypad, and an icon in the panel (click on the panel's colour, or press
the keypad's +, to unfold it).

| Key | Command |
|---|---|
| F1 | Rebuild a turret |
| F2 | Show or hide the hex grid |
| F3 | Free a unit from a fire zone |
| F4 | Capture |
| F5 | Inspect a unit: its state, shots and cargo |
| F6 | Map of the whole planet |
| F7 | Move (the usual mode) |
| F8 | Load, unload, build with a hen |
| F9 | Fire: first unit, target, second unit |
| F10 | End the turn, confirmed on the clock |

### Other keys

| Key | What it does |
|---|---|
| G, H, B, N | Scroll the view (so does the pointer at the screen's edge) |
| 1 to 6, main keyboard | Move the pointer one hex, a key for each direction |
| Shift | Show what kind of hex is under the pointer |
| Alt | Hide or show the panel |
| M | Tide forecast |
| E | Strand a unit on purpose, on a neighbouring hex it could not use |
| D | Offer a computer player an alliance |
| R | Scores so far |
| S | Save, from round 3: the game as it stood when the round began |
| P | Pause |
| J | Hand your side to the computer for good (J again to confirm) |
| Space | Take off, in round 25 |
| Undo or K | Quit, after a question |
| V, C, X | On an STE: the blitter, the DMA sound, or both, on and off |

## When the game refuses

A refused action beeps or does nothing. The usual reasons: too few points left, a unit stranded by the tide, or an enemy
fire zone over the unit or over the hex it is going to.
