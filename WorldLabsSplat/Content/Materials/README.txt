# M_WorldLabsGaussianSplat_v10.uasset — Unlit fallback (VertexColor→Emissive)
# M_WorldLabsProxyMesh_v1.uasset — Opaque DefaultLit black (GBuffer normals for deferred)
# Deferred / scene relighting:
# - Substrate (default in many UE5.8 projects): forward-lit Marble EWA composite (SH0 × Dir/Sky).
# - Classic GBuffer inject only when r.Substrate=0 and r.WorldLabs.DeferredRelight=1.
