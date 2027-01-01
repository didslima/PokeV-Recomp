# Offline material authoring sources

These scripts document the separate texture workflow. They are unnecessary for playing with the renderer. Use a disposable authoring directory and add the repository tools directory to PYTHONPATH for the za package.

The CLI in tools/pbr.py expects a local source inventory and texture archive under source, plus hd_native.dll and texconv.exe beside the script. Supply the original files and dependencies separately. The review scripts are research snapshots for the original directory layout. They require the locally exported folio and ranked inputs, review/Observed-top200.csv, compatible CUDA Python dependencies, RealESRGAN and local Klein weights. The 9B runs use models/klein9q. Review input paths and disk checks before use.

No model weights, game files, texture maps, caches or compiled utilities are bundled.
