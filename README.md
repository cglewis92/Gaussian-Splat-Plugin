# World Labs Unreal Engine 5.8 Gaussian Splat Plugin

Custom (non-Niagara) Gaussian splat importer and renderer for Unreal Engine **5.8**.

## Features

- Offline **zip** import containing a splat (`.ply` / `.spz`) and a **required** collision/proxy mesh (`.glb`)
- Custom vertex-factory + scene-proxy renderer with GPU distance sort
- Marble metric scale + OpenCV→Unreal axis conversion
- **Marble baked look** (after-tonemap SH composite) or **deferred scene-light relight** (proxy normals + SH0 albedo inject)
- Per-splat normals baked from the mesh; invisible shadow-casting proxy + physics collision

## Install

1. Copy `WorldLabsSplat/` into your project's `Plugins/` folder (or this repo as a project plugin).
2. Right-click the `.uproject` → **Generate Visual Studio project files**.
3. Build the project / editor target for **Win64**.
4. Enable **World Labs Gaussian Splat** in Edit → Plugins.

## Zip package layout

```
world.zip
├── manifest.json
├── splats/scene.spz   OR  splats/scene.ply
└── mesh/collision.glb   # required
```

Example `manifest.json`:

```json
{
  "version": 1,
  "name": "RusticKitchen",
  "splat": "splats/scene.spz",
  "mesh": "mesh/collision.glb",
  "coordinate_system": "marble_raw_opencv",
  "metric_scale_factor": 1.0,
  "ground_plane_offset": 0.0
}
```

## Content produced on import

```
/Game/.../RusticKitchen/
  BP_RusticKitchen     # deferred relight enabled
  GS_RusticKitchen
  Collision/
    SM_RusticKitchen
```

## Relighting

- **Off** (`bDeferredRelighting`): Marble baked SH composite (after tonemap).
- **On**: Volinga-style deferred path — black proxy mesh writes normals; splat injects SH0 albedo for Directional/Point/Spot/Sky lights and shadows.
- Zip BPs default to **On**. Toggle on the actor to compare. Global kill switch: `r.WorldLabs.DeferredRelight 0`.

## Notes

- Prefer Marble **high-quality** GLB for normal quality; collider meshes produce softer normals.
- DX12 / Win64 is the first supported platform.
- World Labs HTTP API generation is out of scope for this pass (offline zip only).
- See [`WorldLabsSplat/Docs/PACKAGING.md`](WorldLabsSplat/Docs/PACKAGING.md) for packaging details.
