# Ledge grab (`jp_ledgeGrab`)

`jp_ledgeGrab 1` (server, default 0) lets players grab a ledge while jumping or falling next to it, hang,
shuffle left and right, and pull themselves up.

## Use

- Jump at a wall whose top edge is within reach (between 40 and 70 units above the waist, scaled with
  the model scale). The character grabs it; the saber is put away while hanging.
- Strafe left or right to move along the ledge.
- Forward climbs up; back lets go. The view stays on the wall while hanging, and no attacks are possible.
- A ledge is grabbed only with at least 20 units of air below, and never during a saber attack, on a
  jetpack or in another special jump.

## Notes

- Works on world geometry and on movers that can be grabbed.
- Needs a model whose animation file has the ledge animations (`BOTH_LEDGE_*`): NicJK's humanoid, and
  SWTOR sets exported by Durasteel Studio, have them. Models without them simply never grab.
- Predicted by the client from the server info, so there is no stutter.
