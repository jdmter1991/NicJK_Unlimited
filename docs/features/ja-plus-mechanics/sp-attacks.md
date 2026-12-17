# Single Player attacks (`jp_allowSPattacks`)

`jp_allowSPattacks 1` (server, default 0) brings back moves from Jedi Academy's single player campaign.

## Moves

| Move | How | Styles |
|---|---|---|
| Pull stab / pull swing | Force Pull, then back + attack while the pull is out (25 Force) | fast (stab), medium and strong (swing) |
| Hilt bash | Staff: forward + alt attack with someone right in front, on the ground | staff |
| Double kicks | Staff: alt attack with no direction while enemies are in front and behind (front-back kick) or on both sides (split kick) | staff |
| Spin kick | Staff: alt attack with no direction and three or more around | staff |
| Side and back kicks | Staff: left / right / back + alt attack | staff |
| Long leap | Run with Force Speed, let go of forward, jump (Force Jump 2 or higher) | all |
| Long leap attack | Attack early in the long leap | all |

Kicks and the hilt bash knock down whoever they hit. The pull stab does a fifth of a normal hit; the pull
swing does a full one.

## Bots

With the setting on, bots use the moves where they pay off:

- Staff users kick when an enemy is within kicking range: the hilt bash on an enemy right in front
  (more often while he guards, recovers or swings), the double or spin kick when flanked, a side kick on
  an enemy at the side. A kicked enemy is down, and the bot follows with its stab-down.
- Medium and strong users follow a Force Pull with the pull swing as the enemy arrives, and pull more
  often because of it. Fast users do not (the stab is too weak for its Force cost).
- Any style may close a long gap (about 280 to 520 units, clear path) with Force Speed and the long leap
  attack, more often against an enemy with a gun or one keeping away.
- Staff users stay in the staff style more readily at close range, since the kicks are theirs.

The bot report (`bot_profile` with `bot_profileEval 1`) has a line counting the SP attacks bots tried and
started.
