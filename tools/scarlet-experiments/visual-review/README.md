# Archived visual experiments

This folder preserves 46 separate text diffs from the RTX 4090 review. The build ignores them. The renderer on this branch already includes the selected production changes. No patch from this folder is required to build or play.

The first directory identifies a Git ancestor where each individual diff passed an application check. Paths start at the repository root. Several trials edit the same lines or include diagnostic instrumentation. They are alternatives and cannot be applied as a series. A clean application says nothing about runtime quality.

| Area | Contents | Decision |
|---|---|---|
| Field | Grass density and animation, leaf response, draw distance, stone, alternate paving and painterly rock | Preserve existing integrated controls. The alternative relief and paint trials are retired. |
| Lighting | Material bands, secondary glass and metal response, character experiments | Review history only. Keep the existing character shading. |
| Weather | Waterline, wetness, drops and painted sky | The branch already has the selected rain controls. Keep the original sky. |

The archive omits redundant diffs, machine-local loaders and build-only readback workarounds. The source experiments are distinct from the renderer test harness in [check_visuals.py](../check_visuals.py).
