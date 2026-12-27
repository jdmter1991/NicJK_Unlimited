"""Browse JA targets by move family. A shared physical animation has one decision key."""
import re

STYLES = ("Fast", "Medium", "Strong", "Desann", "Tavion", "Dual", "Staff")
SINGLE = STYLES[:5]
READY = dict(zip(("SABERFAST_STANCE", "STAND2", "SABERSLOW_STANCE", "SABERDESANN_STANCE",
                  "SABERTAVION_STANCE", "SABERDUAL_STANCE", "SABERSTAFF_STANCE"), STYLES))
NUMBERED = dict(A="Directional cuts", S="Attack starts", R="Recoveries", T="Transitions",
                B="Bounces", D="Deflections", V="Reflected attacks",
                H="Broken parries", K="Knockaways", P="Parries")
QUADS = {"T_":"top", "TR":"upper right", "_R":"right", "BR":"lower right", "B_":"bottom",
         "BL":"lower left", "_L":"left", "TL":"upper left"}
GROUPS = ["Directional cuts","Stances","Blocks","Parries","Broken parries","Knockaways",
          "Deflections","Bounces","Reflected attacks","Attack starts","Transitions","Recoveries",
          "Draw and put away","Special attacks","Katas","Kicks","Saber locks","Saber handling",
          "Jumps","Airborne","Landings","Runs","Walks","Strafes","Rolls and dodges",
          "Acrobatics","Crouches","Idles","Ledges and climbing","Swimming","Turns",
          "Hit reactions","Knockdowns and getups","Force actions","Taunts and gestures",
          "Mounted attacks","Other"]


def classify(name):
    """Profiles are browsing associations, not new permissions to perform an attack."""
    n = name.removeprefix("BOTH_")
    def add(group, styles=STYLES, title="", extra=()):
        return dict(groups=[group, *extra], styles=list(styles), label=title or n.replace("_"," ").title())
    if n in READY:
        return add("Stances", [READY[n]], READY[n]+" ready stance")
    if n == "MANUALBLOCK_GUARD":
        return add("Blocks", SINGLE, "Neutral held guard", ["Stances"])
    if n in ("STAND1TO2", "STAND2TO1"):
        return add("Draw and put away", STYLES, "Draw saber" if n.endswith("2") else "Put saber away")
    if re.fullmatch(r"S[167]_S[167]",n):
        return add("Transitions", STYLES, "Change stance "+n)
    pattern = re.fullmatch(r"([ASRTBDVHKP])([1-7])_([A-Z_0-9]{2})_([A-Z_0-9]{2})", n)
    if pattern:
        kind, style, a, b = pattern.groups()
        styles = SINGLE if style == "1" and kind in "VHKP" else [STYLES[int(style)-1]]
        origin = QUADS.get(a, "stance")
        end = QUADS.get(b, "stance")
        label = NUMBERED[kind] + " · " + origin + " to " + end
        if kind == "P":
            # The same five directional poses drive PM_ManualBlockStance and LS_PARRY.
            return add("Parries", styles, "Guard and parry · "+end, ["Blocks"])
        return add(NUMBERED[kind], styles, label)
    if n.startswith("A7_KICK") or n=="A7_HILT":
        return add("Kicks")
    if n in ("A1_SPECIAL","A2_SPECIAL","A3_SPECIAL","A1_SPECIAL_YODA","A6_SABERPROTECT","A7_SOULCAL"):
        styles={"A1_SPECIAL":["Fast","Tavion"],"A2_SPECIAL":["Medium"],"A3_SPECIAL":["Strong","Desann"],
                "A1_SPECIAL_YODA":["Tavion"],"A6_SABERPROTECT":["Dual"],"A7_SOULCAL":["Staff"]}
        return add("Katas",styles[n],extra=["Special attacks"])
    specific = {
        "JUMPATTACK6":["Dual"],"SPINATTACK6":["Dual"],"JUMPATTACK7":["Staff"],"SPINATTACK7":["Staff"],
        "LUNGE2_B__T_":["Fast","Tavion","Dual","Staff"],"FORCELEAP2_T__B_":["Strong","Desann"],
        "JUMPFLIPSTABDOWN":["Medium","Tavion"],"JUMPFLIPSLASHDOWN1":["Medium","Tavion"],
        "STABDOWN_DUAL":["Dual"],"STABDOWN_STAFF":["Staff"],"STABDOWN":SINGLE,
        "A2_STABBACK1":["Fast","Staff"],"A6_FB":["Dual"],"A6_LR":["Dual"]}
    if n in specific:
        return add("Special attacks",specific[n],extra=["Jumps"] if "JUMP" in n or "LEAP" in n else [])
    if n.startswith(("BUTTERFLY","ARIAL_","CARTWHEEL","FLIP_ATTACK","FLIP_HOLD")):
        return add("Acrobatics",extra=["Special attacks","Jumps"])
    if n.startswith(("ATTACK_BACK","CROUCHATTACKBACK","ROLL_STAB","PULL_IMPALE","FORCELONGLEAP_ATTACK","DEFLECTSLASH")):
        return add("Special attacks",extra=["Rolls and dodges"] if n=="ROLL_STAB" else [])
    if re.match(r"V[ST]_AT[RL]_S",n):
        return add("Mounted attacks")
    if n.startswith("LK_"):
        group = n.split("_")[1]
        return add("Saber locks", {"S":SINGLE,"DL":["Dual"],"ST":["Staff"]}.get(group,STYLES))
    if n.startswith(("FJSS_", "ALORA_SPIN", "HANG_ATTACK", "SPIN1")):
        return add("Special attacks")
    if n.startswith(("KYLE_", "PLAYER_PA_", "MELEE", "GRABBED", "RELEASED")):
        return add("Hit reactions")
    if n.startswith(("SHOWOFF_", "VICTORY_", "COME_ON", "MEDITATE", "HEADNOD", "HEADSHAKE")):
        return add("Taunts and gestures")
    if n.startswith(("CEILING_", "HANG_")):
        return add("Ledges and climbing")
    if n.startswith("GUARD_IDLE"):
        return add("Idles")
    if n.startswith("ALORA_FLIP"):
        return add("Acrobatics")
    if n.startswith(("CHOKE", "RESISTPUSH")):
        return add("Force actions")
    if "LOCK" in n or re.match(r"(?:[SDT]{1,2}|B[FLR])_[A-Z]_[A-Z]_",n) or n.startswith(("BF1","BF2","CWCI","CCWCI")):
        return add("Saber locks")
    if "SABER" in n:
        return add("Saber handling")
    if n.startswith(("DEATH","DEAD","FACE_","VT_","VS_")):
        return add("Other",[])
    if "WALL_RUN" in n or "WALLRUN" in n or n.startswith(("WALL_FLIP","FLIP","BACK_FLIP","WALL_REBOUND","WALL_HOLD","WALL_RELEASE")):
        return add("Acrobatics",extra=["Runs"] if "RUN" in n else [])
    if "LAND" in n:
        return add("Landings",extra=["Jumps"])
    if "INAIR" in n or n.startswith(("IN_AIR","FALLING","FORCEINAIR")):
        return add("Airborne",extra=["Jumps"])
    if "JUMP" in n or "LEAP" in n:
        return add("Jumps")
    if "LEDGE" in n or "CLIMB" in n or "LADDER" in n:
        return add("Ledges and climbing")
    if n.startswith(("KNOCKDOWN","GETUP","FORCE_GETUP","FORCEGETUP")):
        return add("Knockdowns and getups")
    if any(w in n for w in ("DODGE","ROLL","HOP_")):
        return add("Rolls and dodges")
    equip = ["Staff"] if n.endswith("_STAFF") else ["Dual"] if n.endswith("_DUAL") else STYLES
    if "STRAFE" in n:
        return add("Strafes",extra=["Runs"] if "RUN" in n else ["Walks"])
    if n.startswith("RUN"):
        return add("Runs",equip)
    if n.startswith("WALK"):
        return add("Walks",equip)
    if "CROUCH" in n:
        return add("Crouches",extra=["Walks"] if "WALK" in n else [])
    if "SWIM" in n:
        return add("Swimming")
    if "TURN" in n:
        return add("Turns")
    if n.startswith(("STAND","IDLE","REST")):
        return add("Idles")
    if n.startswith(("PAIN","HIT","BASH","STUMBLE","STAGGER","SPLAT")):
        return add("Hit reactions")
    if n.startswith(("FORCE","MINDTRICK","LIGHTNING","DRAIN","GRIP","HEAL")):
        return add("Force actions")
    if "TAUNT" in n or "GESTURE" in n or "BOW" in n:
        return add("Taunts and gestures")
    return add("Other",[])
