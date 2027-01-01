# Legacy texture packs

Convert a GLideN64 `.htc` cache into an RT64 `.rtz` pack with:

```powershell
python tools\texture_packs\htc_to_rtz.py "path\to\pack.htc" "path\to\pack.rtz"
```

Then install the `.rtz` through the game's Mods menu. The converter reads the
source cache without modifying it. It can also accept an optional
Real-ESRGAN executable to upscale textures 4x:

```powershell
python tools\texture_packs\htc_to_rtz.py "path\to\pack.htc" "path\to\pack.rtz" "path\to\realesrgan-ncnn-vulkan.exe"
```

`zip_to_rtz.py` converts ZIP archives of Rice-named PNG textures using the
same RT64 pack format. `old_htc_to_pack.py` can write the intermediate folder
directly, and `upscale_pack.py` can upscale an existing pack folder.
