"""Browsing is independent of the destination body or chosen donor."""
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core.forge_roles import classify, STYLES, SINGLE


class RoleTests(unittest.TestCase):
    def test_defense(self):
        for style, affected in [(1,SINGLE), (6,["Dual"]), (7,["Staff"])]:
            for d in ("T_","TR","TL","BR","BL"):
                role = classify(f"BOTH_P{style}_S{style}_{d}")
                self.assertEqual(role["groups"], ["Parries", "Blocks"])
                self.assertEqual(role["styles"], list(affected))
        self.assertIn("Blocks", classify("BOTH_MANUALBLOCK_GUARD")["groups"])
        self.assertIn("Broken parries", classify("BOTH_H1_S1_BL")["groups"])
        self.assertIn("Knockaways", classify("BOTH_K7_S7_TR")["groups"])

    def test_attacks(self):
        for i, style in enumerate(STYLES,1):
            for prefix,kind in [("A","Directional cuts"),("B","Bounces"),("D","Deflections"),("T","Transitions")]:
                r = classify(f"BOTH_{prefix}{i}_TR_BL")
                self.assertEqual(r["groups"], [kind])
                self.assertEqual(r["styles"], [style])
        self.assertIn("Katas", classify("BOTH_A1_SPECIAL_YODA")["groups"])
        self.assertIn("Saber locks", classify("BOTH_LK_DL_ST_S_B_1_L")["groups"])

    def test_movement(self):
        for key,kind in [("RUN2","Runs"),("WALKBACK1","Walks"),("FORCEINAIR1","Airborne"),
                         ("LAND1","Landings"),("FORCEJUMP1","Jumps"),("ROLL_F","Rolls and dodges")]:
            r = classify("BOTH_"+key)
            self.assertIn(kind, r["groups"])
            self.assertEqual(r["styles"], list(STYLES))
        self.assertEqual(classify("BOTH_RUN_DUAL")["styles"],["Dual"])
        self.assertEqual(classify("BOTH_WALKBACK_STAFF")["styles"],["Staff"])

    def test_ready(self):
        for name,style in zip(["SABERFAST_STANCE","STAND2","SABERSLOW_STANCE","SABERDESANN_STANCE",
                               "SABERTAVION_STANCE","SABERDUAL_STANCE","SABERSTAFF_STANCE"],STYLES):
            r=classify("BOTH_"+name)
            self.assertEqual(r["groups"], ["Stances"])
            self.assertEqual(r["styles"], [style])
