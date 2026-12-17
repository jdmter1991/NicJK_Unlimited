# WoW weather on cooked WoW maps

WoW maps exported by wow.export's JATWorldBuilder show WoW's weather the way the WoW client draws it, driven by the
real weather at the server host (like the day/night cycle follows the host's clock).

## The chain

1. **Server** (`codemp/game/g_wowworld.c`, `g_main.c` `G_WoWWeatherFrame`)
   - `g_wowWeather real` (default) asks open-meteo.com every `g_wowWeatherRefresh` minutes for the current
     weather code and wind at `g_wowLocation` ("lat,lon", or "auto" from the host's public address).
   - The WMO code becomes a kind and grade (`WoW_FromWMO`): fog (45, 48), drizzle (51-57), rain (61-67, 80-82),
     snow (71-77, 85, 86), thunder (95-99), else wind at 30 km/h or more; grades 1 light, 2 medium, 3 heavy.
   - `G_WoWWeatherState` turns that into WoW's weather state, which is the Weather.db2 row WoW's servers send:
     1 fog, 2 drizzle, 3/4/5 rain, 6/7/8 snow, 22/41/42 sandstorm. A thunderstorm is heavy rain (5) with thunder.
   - **Zone climate** (`g_wowWeatherClimate 1`, default): only the weather WoW's servers give the map's zone, from
     the `.twweather` `climate` line. Real rain shows as snow where the zone only snows, and the other way round.
     Wind becomes a sandstorm only where the zone has sandstorms. Fog and drizzle come only where the zone has some
     weather. A zone with no weather stays fine whatever the real weather is.
   - Manual: `g_wowWeather none|fog|drizzle|rain|snow|thunder|sand|<state number>` at `g_wowWeatherIntensity`
     (below 0.4 light, below 0.7 medium, else heavy, as WoW's servers grade it).
   - Sent as the effect configstring `*wow <state> <intensity> <thunder>`.
2. **cgame** (`cg_main.c` `CG_ParseWeatherEffect`, `CG_WoWWeatherSound`): passes it to the renderer and loops the
   state's ambient sound (and the thunder state's while it thunders). Cold breath shows in snow.
3. **Renderer** (`rd-vulkan/tr_wowweather.cpp`, plus `tr_tworld.cpp`, `tr_sky.cpp`, the tworld shader)
   - **Particles:** WoW's particulate volumes for the state (`weather/<name>.pv`, WoW's own `.pvdata` JSON).
     - Particles live in a box around the camera.
     - They are drawn as streaks along their velocity or as camera-facing quads, with WoW's sheet animation,
       colour, opacity, blend mode and ambient lighting.
     - Falling particles splash with the volume's ground particulate and stop at roofs. Roof heights come from
       a cache of downward traces, 64 units apart.
   - **Light:** blends towards the storm LightParams (Light.db2 `LightParamsID[2]`, exported as `.twlight` `storm`
     lines) by the state's TransitionSkyBox. This includes WoW's exponential storm fog.
   - **Sky:** the storm sky slices (`stormslice`) are drawn over the sky by the same weight.
   - **Lightning:** flashes the light using Lightning.db2 row 12's strike, hold and fade times, colour and
     brightness.
   - **Transitions:** a new state fades in over `r_tworldWoWWeatherFade` seconds while the old one fades out.
   - **Cvars:** `r_tworldWoWWeather` (1 on, 0 off), `r_tworldWoWWeatherDensity` (particle count scale, like WoW's
     weatherDensity), `r_tworldWoWWeatherFade` (seconds).

## Files (wow.export `JATWorldBuilder.write_weather`, `read_light`, `render_sky`)

- `maps/<map>.twweather` (version 2): one line each.

  | Line | Contents |
  |---|---|
  | `climate` | The zone's weather kinds. |
  | `state` | Per Weather.db2 row: id, type, TransitionSkyBox, OverrideCount, OverrideOpacity, effect colour, Lightning row, ambient sound. |
  | `volume` | Each particulate volume of a state. |
  | `lightning` | Lightning.db2 row 12. |
- `maps/<map>.twlight`: two kinds of lines.

  | Line | Contents |
  |---|---|
  | `storm` | Every half hour, the day line's 27 values from the storm LightParams, then fog start, density per game unit, end and colour. |
  | `stormslice` | The storm sky box at 8 times of day. |
- Shared by all maps:
  - `weather/<volume>.pv` and `weather/<fid>.png`
  - `sound/wow/weather/<fid>.wav`: WoW's Ogg Vorbis decoded to PCM, since the engine plays .wav and .mp3.

## Zone climates (`WOW_ZONE_CLIMATE` in the builder)

The zone's weather is the server's choice and is not in the client's data. The kinds come from the emulators'
zone weather tables (AzerothCore `game_weather`) and warcraft.wiki.gg's weather effects list.

| Weather | Zones |
|---|---|
| Rain | Elwynn and Stormwind, Durotar and Orgrimmar, Arathi Basin |
| Snow | Alterac Valley, Dun Morogh, Winterspring |
| Sand | Tanaris, Silithus, Uldum, Badlands |
| None (always fine) | Warsong Gulch, Eye of the Storm, Isle of Conquest, Silvermoon and Eversong, the Argus maps, Seething Shore |

## Readings of unknown values

These are WoW values whose meaning is not public; this is how they are read here.

- **Group size:** the half size of the particle box, in yards.
- **`cameraNearFade` / `cameraFarFade`:** particles fade in over the near distance from the camera, and fade out
  from the far distance to the box's edge. This is why rain sheets (near 55, far 70) stand only in the distance.
- **`wanderSpeed`:** yards per second at the peak of a sine wander of `wanderAmount`.
- **`useAmbientLighting`:** colour times (ambient + direct x the sun's height) x `ambientLightingScalar`.
- **Storm light:** the blend weight is TransitionSkyBox (1 on almost every row) times the fade, whatever the grade.
- **Lightning:** Lightning.db2 row 12 gives an interval of 0 0, so strikes come every 4 to 20 seconds.
  Bolts are not drawn, only the flash.
- **Fade time:** the client's is not documented; 10 seconds by default.
- **Not done:** WoW's wind (WindSettings) and its soft-particle depth fade.
