# Baked lightmaps (static shadows)

<img src="../GameData/Screenshots/Showcase_Lightmap_SilentPines.png" width="100%" alt="Silent Pines with its baked sun lightmap" />

The engine has no shadow maps, so without help an outdoor level renders unlit: trees, cliffs and buildings never shade
the ground. Since b161 a world can carry **one baked, top-down lightmap** over its ground plane, the way late-90s
engines did it. The baker is `Source/World/LightmapBaker.hpp` (header-only, raylib-free; the client, the editor and
`test_lightmap` compile the same code).

## What the texture holds

| Channel | Meaning |
|---|---|
| R | Sun visibility: soft shadow from jittered rays inside a small sun cone. |
| G | Sky visibility: ambient occlusion from cosine-weighted hemisphere rays. |
| B | Reserved (255). |
| A | Ground height, `(y - yMin) / yRange`. The shader fades the lightmap out on things standing above the ground, so a tree crown is not darkened by its own trunk's shadow. |

Occluders are the heightfield plus every triangle of the world. Alpha-cut foliage cards count as partly transparent,
so a forest gives dappled shade instead of black squares.

## Baking

```sh
Angels95 --world Sektor_01_SilentPines --bake-lightmap        # default texel size
Angels95 --world Northwind_Refinery    --bake-lightmap 0.5    # texel size in world units
```

The bake loads the world like a `--shot` run (placed meshes stream in during the settle frames), writes
`Worlds/<W>/oztex/lightmap.png`, adds or replaces the `lightmap` line in `World.ozone`, and quits. In AngelEd use
*Tools > Build Lightmap*; the editor keeps the line across saves.

Re-bake after moving geometry or changing the sun or moon. Generators that rewrite a world should keep the existing
`lightmap` line (`tools/gen_moonlit_hill_dm.py` does).

## The `lightmap` line

```
lightmap <png> x0 y0 sizeX sizeY zMin zRange sunX sunY sunZ
```

OZONE coordinates (Z up). `x0 y0 sizeX sizeY` is the baked rectangle, `zMin zRange` the height range packed into
alpha, and `sun*` the direction towards the sun or moon used for the bake.

## Worlds with a lightmap (b161)

| World | Texel | Light |
|---|---|---|
| `Sektor_01_SilentPines` | regional 1600 x 1000 zone | sun |
| `Northwind_Refinery` | 0.5 (483 x 484) | moon |
| `Moonlit_Hill_DM` | 1.0 (400 x 400) | moon |
| `Moonlit_Hill` (Moonlit Sanctuary) | 400 x 400 area | moon |

See also [Lighting Plan](Lighting-Plan) for dynamic lights and the shadow work that is still design only.
