# Packaging a World Labs zip for Unreal

## Layout

```
MyWorld.zip
├── manifest.json
├── splats/
│   └── scene.spz   # or scene.ply
└── mesh/
    └── collision.glb   # REQUIRED — baked normals + physics/shadows
```

## manifest.json

See `example_manifest.json`.

| Field | Meaning |
|-------|---------|
| `metric_scale_factor` | From Marble `semantics_metadata` |
| `ground_plane_offset` | From Marble `semantics_metadata` (meters, Y) |
| `coordinate_system` | `opengl` (modern Marble default) or `opencv` / `marble_raw_opencv` (legacy). Always remapped to Unreal Z-up + cm. |
| `mesh` | Path to `.glb` / `.gltf` (required) |

## Import

1. Enable the **World Labs Gaussian Splat** plugin.
2. Drag the `.zip` into the Content Browser (or Import).
3. Content created:

```
/Game/.../MyWorld/
  BP_MyWorld          # scene relight ON after normal bake
  GS_MyWorld
  Collision/
    SM_MyWorld
```

4. Place `BP_MyWorld` in the level.

Import **fails** if the zip has no mesh or GLB import fails. Lone `.ply` / `.spz` can still be imported via the Gaussian Splat Asset factory (baked Marble look only, no scene relight).

## Relight modes

| Mode | Control | Behavior |
|------|---------|----------|
| **Marble baked** | Actor `bDeferredRelighting` = off | After-tonemap full view-dependent SH — viewer-accurate look |
| **Scene relight** (zip default after normal bake) | Actor `bDeferredRelighting` = on | **Substrate (PLexplore):** forward-lit EWA composite — SH0 × Directional/Sky/Point/Spot/Rect using baked normals; hidden mesh casts shadows. **Classic GBuffer:** Volinga inject when `r.Substrate=0` and `r.WorldLabs.DeferredRelight=1`. |

Tune with `AmbientResidual` (default 0 = pure scene lights; raise to keep some baked look), `AmbientScale` (sky), `DirectionalScale`, `LocalLightScale`.

Debug: `r.WorldLabs.SplatRelightDebug` — `1` = normals, `2` = N·L (legacy VF); `3`/`4` = GBuffer inject viz when inject is active.

## Tips

- Prefer Marble **high-quality mesh** GLB for normal bake quality.
- Collider-only meshes work for physics/shadows but produce softer normals.
- Toggle **Enable Deferred Relighting** on the placed BP to A/B against baked Marble look.
- Moving the Directional Light or Sky should visibly change splat shading when relight is on.
