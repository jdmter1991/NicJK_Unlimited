# WoW day/night cycle, live sky and weather for WoW maps

Goal: a WoW map in NicJK looks like the same place in WoW at any time of day, with WoW's sky and weather.
Everything stays behind the WoW lighting switch (`r_tworldWoWLight`) and only touches maps that have the WoW files;
Naboo and other maps are never affected.

## 1. Day/night light (builder + renderer)

- **Builder:** `.twlight` version 2 holds WoW's whole day, not one moment. FogDataProvider already blends the zones'
  LightParams and interpolates LightData by time (0–2880 half-minutes). For every LightData key time of the zones
  around the map centre (plus the day table's sun keys), write one row:
  - sun direction (WoW's day table, or the LightParams sun override);
  - direct, ambient, horizon and ground ambient colours;
  - the six sky colours;
  - fog colour, start and end;
  - close and far river and ocean colours;
  - shadow opacity.
- **Renderer:**
  - `r_tworldWoWTime`: -1 follows a running clock, 0–2880 holds a fixed time.
  - `r_tworldWoWDayLength`: minutes per WoW day, default 48 like WoW.
  - The renderer interpolates the rows exactly as the client does (linear between keys, wrapping at midnight).
  - The sun, ambient and fog uniforms come from that interpolated row.
  - The baked sun shadow is for one sun direction, so its strength scales with sun height and shadow opacity. At
    night it fades out, and the moon's light (WoW's night direct colour) takes over.
- **Bakes:** the AO and the GI sky part do not depend on the hour and stay. The baked bounce light is scaled by the
  row's direct colour relative to the colour it was baked with.
- **Real time at the host (default):** WoW follows the realm's clock, so the server sends its local time of day
  (`g_wowRealTime 1` -> server info `g_wowClock`, game `g_wowworld.c`). cgame keeps it running in
  `r_tworldWoWServerTime`, and the renderer follows it while `r_tworldWoWTime` is -2 (its default). Every client
  sees the same hour.

## 2. Live sky

- **Builder:** the sky is rendered at N times of day (default 8: every 3 hours). Each time gives six faces of
  WoW's sky dome colours plus the skybox model at that time; skyboxes with flag 0x1 animate with the time of day.
  They are stored as `textures/wow/<map>/sky_<hh>_<face>`.
- **Renderer:** the sky shader cross-fades between the two nearest times. The sun and moon disc and glow are drawn
  at the live sun direction, in WoW's sun colour.
- **Later:** play the skybox model live as a model (moving clouds, rotating planets) once the WoW model runtime can
  draw M2 animation; the baked slices are the first version.

## 3. Weather

- WoW's weather is a server choice per zone (rain, snow, sandstorm, plus intensity), described client-side in
  `Weather.db2`: effect type, texture, colour, sound, and the light/skybox it switches to.
- **Builder:** writes `maps/<name>.twweather` with the zone's possible weather kinds, their Weather.db2 rows, and
  the textures and sounds they need.
- **Game:**
  - `g_wowWeather` (server) picks the weather: `real` (default) is the real current weather at the host, from
    open-meteo.com every `g_wowWeatherRefresh` minutes. The location is `g_wowLocation "lat,lon"`, or `auto`, the
    host's approximate place from its public address via ip-api.com. Plain HTTP, no keys, in a background thread.
    The WMO weather code becomes rain or snow at light / moderate / heavy intensity. Other values are `none`,
    `rain`, `snow`, `sand` (at `g_wowWeatherIntensity`) and `auto` (the map's default from `.twweather`).
  - The weather is sent to clients through a configstring.
  - cgame plays it with the engine's world effects (rain, snow, sand: `R_WorldEffectCommand`), using WoW's
    textures and density.
  - The weather's LightParams (the darker storm light) is blended in through step 1.

## 4. WoW effect cards (done in this round)

Fog, mist, light shafts and clouds: two-texture combiners, scrolling textures and edge fade
(`maps/<name>.twfx` + `.tuv2`, tile code 251, `r_tworldWoWFx`).

## Order

1. Day/night light (rows, time cvars, renderer interpolation, shadow fade, server sync).
2. Sky slices and the sun/moon disc.
3. Weather.

Each step is checked against WoW screenshots of the same place and hour.
