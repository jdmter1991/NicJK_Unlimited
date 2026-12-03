"""Put the lamp rows of an earlier <mapname>_shadow.dds under a freshly baked sun shadow map.
  py splice_lamp_rows.py <new sun-only .dds> <earlier full .dds (sun rows + lamp rows)> <out .dds>
The lamp rows (tools/bake_lamp_occlusion.py) do not depend on the sun map, only on the lamps and the collision
mesh; when only the sun map was re-baked (tools/bake_sun_shadow.py), this saves the long lamp bake. Both maps must be
equally wide and the sun part equally high (the .tlampocc file records that height)."""
import sys, struct
new, old, out = sys.argv[1:4]
a = open(new, "rb").read(); b = open(old, "rb").read()
HD = 148                                    # "DDS ", header, DX10 header
ha, wa = struct.unpack_from("<2I", a, 12); hb, wb = struct.unpack_from("<2I", b, 12)
assert wa == wb and hb > ha and len(a) == HD + wa * ha * 2 and len(b) == HD + wb * hb * 2, (wa, ha, wb, hb, len(a), len(b))
open(out, "wb").write(b[:HD] + a[HD:] + b[HD + wa * ha * 2:])
print("sun rows %d (new), lamp rows %d (kept), %d x %d" % (ha, hb - ha, wa, hb))
