# Saber systems and the Manual Block Button

The button works the same way in every NicJK saber system. While it is held, a saber attack is blocked as long as
block points remain (see [README.md](README.md)); what the button changes in each system's own block decision:

| System | Selected by | Block input | Held block |
|---|---|---|---|
| JKA (default) | neither setting below | Shared | `WP_SaberCanBlock`: always blocks with points; not with no saber, in a stagger or in an own attack. The outcome is `G_ManualBlockReact` (points, synced knockaway and bounce, guard break) instead of the clash code's random outcomes. Also in the SP style damage mode. |
| JK2 1.02 | `g_jk2_102sabersystem 1` | Shared | `WP_SaberCanBlock_JK2`: the same rule; the JK2 hit code calls the same `G_ManualBlockReact`. The JK2 1.02 pmove calls the shared input and stance code. |
| jka_jk2_1.02 | `g_jka_jk2_102sabersystem 1` | Shared | JKA's code with its own tuning profile: as JKA. |

Without the button held (or with `cg_manualBlock 0` / `g_manualBlock 0`) every system blocks exactly as before.
Projectiles and thrown sabers: unchanged in every system.

There is no Revenge of the Sith system in NicJK yet; when it comes it owns its block natively
([native-block.md](native-block.md)).
