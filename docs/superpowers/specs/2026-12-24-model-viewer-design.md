# 3D model viewer with materials: design

**Goal:** show 3D models with their textures and materials, give useful tools to examine them, and
add an example that draws one textured model.

## Decisions

* OpenGL ES 3 through `GLSurfaceView`, no engine (Filament would add megabytes per ABI).
* Parsers, materials, camera and measurements in `core/assets`, tested on the JVM; only drawing and
  menus in `feature/assets`.
* Every format becomes the metallic-roughness model of glTF. MTL's shininess turns into roughness.
* Lights are formulas in the shader: no environment image to ship or to load.
* Performance: draws on demand, one image decoded per frame, textures within 192 MB, geometry sent in
  pieces of 1 MB, edges built only when the wireframe is first shown, at most 256 parts.

## Tools, and what each is for

| Tool | Answers |
| --- | --- |
| Base color, normals, roughness, metallic, occlusion | Is each map right, and in the right place? |
| UV checker | Are the texture coordinates stretched or outside of the image? |
| Face sides | Which faces are inverted (invisible in games with culling)? |
| Clay, wireframe, X-ray | Shape and triangle density without the textures |
| Parts | Which object or material is this? |
| Grid, bounding box, size, Z up | Scale and orientation before loading it in a program |
| Open edges, volume, triangles without area | Can it be printed or used for physics? |
| Missing textures | Why is the model gray? |

Left out: animations and skins, Draco/meshopt/Basis (each needs a decoder), editing the model.
