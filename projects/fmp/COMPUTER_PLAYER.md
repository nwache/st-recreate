# How the computer player thinks

How a robot player of Full Metal Planète decides what to move, attack, capture and collect. Everything here is read
from the reconstructed C, which is verified against the original's instructions; the numbers are the original's own.

## The short version

The robot has no long-term strategy and never looks ahead. Each turn it runs a fixed list of priorities, and at each
step it takes the best-scoring thing it can **finish with the action points it has left**:

1. **Tidy up**: free units caught in enemy fire, separate tanks on adjacent mountains.
2. **Fight** until nothing more can be attacked: seize a defenceless astronef, else the better of the best capture
   and the best shot.
3. **Save** up to 10 points for the next turn.
4. **Gather**: build crabs and tanks from ore, then carry ore home. In turns 23 and 24, walk home instead.
5. **Turn 25**: board everything it can, then take off.

It fights before it gathers, so ore only gets the points that fighting left over. The six robots run the same code: their
personality is a table of unit values, their alliances, and one of them cheats.

## Where the code is

| File (`recreate/src/`) | What it holds |
|---|---|
| `ai_turn.c` | landing, deployment and the turn itself: `computer_turn`, `ai_fight`, `ai_gather` |
| `ai_tactics.c` | the planners (choose), the executors (carry out), the ore and boarding logic |
| `ai_script.c` | the actions (`run_ai_command`), the remembered errands, path tracing |
| `ai_plan.c` | the carriers that can fetch ore |
| `pathfind.c` | the move graph and the shortest-path search |
| `board_setup.c` | the fire zones (`apply_tide_to_board`, `mark_fire_zone`) |

## Turns 1 and 2: landing and deployment

**Landing** (`computer_choose_landing`): a random site from 1 to 14, redrawn until it is neither taken nor next to a
taken one (`site_conflicts`). The quality of the site is not judged.

**Deployment** (`computer_deploy`): not computed. Each site has a file, `DEPLOI01.DEP` to `DEPLOI14.DEP`, that gives the
hex of every unit, so a robot always opens the same way from the same site. Some files place fewer units than the player
owns (sites 1, 4 and 13, for instance); the rest stay in the hold and can come out later.

If you click or press a key during a robot's landing animation, you place its astronef and its units yourself. The robot
plays normally from turn 3.

## A turn, from turn 3 on

```mermaid
flowchart TD
    A[Count action points] --> B[Maybe break alliances with humans]
    B --> C[Cheater only: maybe sink a human's unit]
    C --> D[Step out of enemy fire zones]
    D --> E{Turn 25?}
    E -- yes --> F[Set the take-off cost aside, board units, take off]
    E -- no --> G[Separate tanks on adjacent mountains]
    G --> H[Fight until no attack is possible]
    H --> I[Set aside 0, 5 or 10 points]
    I --> J{Turn 23 or 24?}
    J -- no --> K[Build, load and haul ore]
    J -- yes --> L[Walk the units back to the astronefs]
    K --> M[Bank the points left]
    L --> M
```

### Action points

A robot gets the same points as a human (`start_turn_points`):

> base + points banked last turn + 5 for each astronef owned beyond the first

The base is 5 in turn 3, 10 in turn 4 and 15 from turn 5. It loses 5 if two of the player's tanks stand on adjacent
mountains. At the end of the turn the points left are banked in steps of 5, 10 at most.

After the fight, the robot puts 10 points aside if it has more than 10 left, 5 if it has more than 5, and none otherwise
(`points_kept_back`). Gathering can only spend the rest.

## What it knows about the board

**Where a unit can go.** Before planning, the robot builds a graph of the hexes a unit may enter, for tanks, super tanks
and boats (`ai_build_move_graphs`). A hex is closed when the terrain is wrong at the current tide, when it is occupied, or
when it lies in another player's fire zone. A breadth-first search (`path_search`) then gives the cost of reaching every
hex, one point per step.

**Fire zones.** A hex is in a player's fire zone when at least two of that player's working combat units can reach it.
The range is 2 hexes, or 3 for a super tank or a tank on a mountain. Allies' zones block the robot too.

**Who can attack** (`ai_find_shooters`): its tanks, super tanks and boats that are not stuck; turrets too, for shots only.
Units being carried count as well. One in a crab or barge starts from its carrier's hex. One in an astronef's hold may
come out by any intact turret, at most two units per type and astronef. So a robot can unload a tank and attack with
it in the same turn.

## The fight

`ai_fight` repeats this loop until there is nothing left to do:

1. If an astronef without turrets can be reached, **seize it**, rebuild its turrets, and start again.
2. Rebuild any turret waiting for it (2 points each, only outside enemy fire).
3. Find the best capture and the best shot on the whole board.
4. Carry out the one with the higher score; a tie goes to the capture.

The board is evaluated afresh after each action. **There is no minimum score**: if an attack is possible, the robot makes
it, however poor. What stops the fight is a lack of points, shots or reachable targets.

### Seizing an astronef (`ai_plan_astronef_capture`)

The target is any enemy astronef whose turrets are all destroyed. The robot sends the unit with the cheapest path to a
hex next to one of its turrets, provided a point is left for the capture. There is no scoring: this comes before everything
else. It earns 5 points at once, and 5 more on every later turn.

This is the one attack that **ignores alliances**: an ally's defenceless astronef is taken too.

### Which units are targets

For captures and shots, every unit of a player who is not an ally, except units being carried, pontoons and astronefs.
In addition, a capture cannot take a turret or a unit inside another player's fire zone, and a shot ignores destroyed
turrets. Robots never shoot at ore.

### Scoring a capture (`ai_plan_capture`)

A capture takes two units next to the target and costs 1 point. The robot tries every ordered pair of units, on every
pair of hexes around the target:

> score = 2 × target value + preference of unit A + preference of unit B − steps moved

### Scoring a shot (`ai_plan_shot_at`)

A shot takes two units in range, each with one of its two shots left, and costs 2 points. The robot tries every ordered
pair, on every pair of hexes within 3 of the target:

> score = target value + preference of unit A + preference of unit B − steps moved − 5

A capture therefore counts the value twice, and a shot counts it once with a penalty of 5. For the same target the robot
captures when it can, and shoots at what it cannot capture: turrets and units protected by a fire zone.

While it tries a pair, the robot really places the first unit on its hex and then searches the second unit's path, so the
two never block each other. Both formulas also lose a point when the plan leaves two tanks on adjacent mountains, and
the robot reserves that point to separate them after the fight.

### Entering a fire zone to shoot

The manual's "Second Arrival" rule lets the second shooter enter a fire zone if the shot removes that zone. The robot
applies it (`overlay_fire_zone`): for the second unit only, it reopens the hexes that lie **exactly** at the target's
maximum range and are covered by exactly two enemy units, the target being one of them. Hexes closer in stay closed, even
where the shot would free them, so the robot misses some legal attacks.

### What a target is worth (`ai_unit_value`)

The usual values (robots 5 and 6; the others change a few, see below):

| Super tank | Turret | Weather layer | Barge | Boat | Crab | Tank |
|---|---|---|---|---|---|---|
| 40 | 30 | 25 | 20 | 15 | 12 | 10 |

- A crab, barge or layer adds its cargo: 5 per ore, and the value of each unit aboard.
- **An astronef's last turret is worth 3000.** Nothing competes with it: once the robot can shoot the last turret, it
  does, and it then seizes the astronef if a unit can still reach it.

The *preference* of an attacking unit is zero or negative. It makes the robot reluctant to use that type, super tanks above
all.

### Example

Robot 6 can attack with two ordinary tanks, preference 0:

| Option | Steps | Score |
|---|---|---|
| Capture a tank (10) | 2 | 2 × 10 − 2 = **18** |
| Shoot the same tank | 2 | 10 − 2 − 5 = **3** |
| Shoot a turret (30) | 4 | 30 − 4 − 5 = **21** |
| Capture a barge (20) with 2 ore | 6 | 2 × (20 + 10) − 6 = **54** |

It captures the barge for 7 points, then plans again with the points left.

## Gathering ore (turns 3 to 22)

`ai_gather` spends the remaining points in this order.

**1. Build a unit** (`ai_layer_fetch_and_build`). The weather layer goes to the ore with the shortest path, loads it and
turns it into a unit. The first line that applies is chosen, if the reserve still has that unit:

1. a crab, if the robot has none;
2. a tank, if it has fewer than 4 per astronef;
3. a crab, if it has fewer than 2.

**2. Load the ore next to its astronefs** (`ai_astronefs_load_ore`), 1 point each.

**3. Haul ore** (`ai_ore_haul_step`, 10 rounds at most), with crabs and barges that are empty or already carry ore:

- A **full** carrier goes home. When it arrives, the astronef takes it aboard with its load; it can come out again by
  a turret for the next trip.
- A carrier with room left goes for more ore. It does not head home half full.
- The robot picks the carrier and ore with the lowest *path to the ore + distance from the ore to the astronef*. A full
  carrier competes with its distance home.

**It remembers these errands.** The layer's errand and the current haul are stored in the player's command list
(`ai_commands`), which lasts from turn to turn and is saved with the game. They are the only plans that outlive a turn.
An errand is dropped if its unit is lost or stuck, or if the ore is gone or comes under enemy fire.

## The end of the game

- **Turn 21**: a robot always refuses the early take-off (`ask_take_off`).
- **Turns 23 and 24**: it still fights first, then stops gathering. Each free unit 3 steps or more from an astronef's
  surroundings takes one step towards them, in turn, until the points run out.
- **Turn 25**: no fighting. The robot sets the take-off cost aside (4 minus the turrets left, per astronef), then boards
  units one at a time, nearest first. A carrier gains 2 for each ore aboard. All its astronefs then take off;
  `computer_take_off` does not check that the points were enough.

## The six personalities

`player_is_computer` holds the robot's kind, 1 to 6. The names are the set-up screen's defaults, in the order of its icons.

| Kind | Name | Target values that differ | Preference (attackers) | Starts allied with kinds |
|---|---|---|---|---|
| 1 | CALVIN ROBOT INC | tank 5, boat 17 | tank −5, super tank −10 | 1, 3, 6 |
| 2 | DELIRIUM GALAXY | tank 5, boat 17 | super tank −20 | 2, 3, 4, 6 |
| 3 | HEYWOOD CLARKE | **turret 80** | super tank −30 | 1, 2, 3 |
| 4 | DEREC CONSORTIUM | **super tank 80, layer 60** | tank −2, super tank −10 | 2, 4, 6 |
| 5 | CHEATER HIJACKER | none | super tank −10 | 5 |
| 6 | BLACK STAR | none | super tank −10 | 1, 2, 4, 6 |

- **Kind 3** goes for turrets, the first step towards seizing an astronef.
- **Kind 4** hunts super tanks and weather layers.
- **Kind 5 cheats** (`ai_kind5_sink_human_unit`). One turn in four it picks a human at random, wipes their banked points
  half the time, and sinks one of their units without a shot: the first found of layer, super tank, barge, boat, crab
  and tank. A unit being carried is spared.
- A human who hands over their side with the J key becomes kind 1.

The value tables also have a column for ore (15 for kinds 3 and 4), but the code never reads it: ore always counts 5.

### Alliances

Robots allied at the start stay allied, whatever happens around them. They do not attack each other, except to seize a
defenceless astronef.

With a human, alliances are mostly luck:

- **Offering one** (`propose_alliance`): the robot accepts **1 time in 32**. The "OK" on the screen comes from a
  *separate* draw and appears half the time, so it does not tell you whether the robot accepted. A new offer also replaces
  the previous answer: repeating it will probably cancel an alliance you had.
- **Keeping one**: at the start of each of its turns, the robot breaks it 1 time in 8. The loop stops one player short, so
  an alliance with the **last** player in turn order is never broken this way.
- Shooting at a robot or capturing one of its units ends the alliance.

## What it does not do

These follow from the code, and are the ways to beat it:

- **It does not anticipate.** It never considers your reply, so a poor target can lure its units forward.
- **It does not defend.** No step protects an astronef, its turrets or its carriers.
- **It ignores the tide forecast.** It plans with the current tide only, and can leave units where the next tide will
  strand them.
- **It does not combine actions.** Each attack is judged alone: it never shoots a first unit in order to open the way to
  a second.
- **It does not use pontoons**, and never loads combat units into a crab or barge to move them.
- **It does not play for the score.** Neither its own score nor its opponents' has any influence.

Chance only plays a part in the landing site, the alliances and the cheating. The rest is deterministic: the same position
always gives the same moves.

## How a decision becomes a move

A planner fills a `struct ai_plan` (the units, their hexes, the target). An executor traces the paths and calls
`ai_run_action` for each action; `run_ai_command` carries it out and takes the points.

| Action | Points |
|---|---|
| Move | 1 per step |
| Load, unload, put a barge down, build | 1 |
| Capture a unit or an astronef | 1 |
| Shoot (both units together) | 2 |
| Rebuild a turret (done directly by `ai_rebuild_turrets`) | 2 |

The overview map on the screen during a robot's turn is shown while it plans (`computer_view_update`).
