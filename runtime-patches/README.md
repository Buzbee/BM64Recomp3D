# Runtime patches

`rt64_stereo_extras.patch` extends RT64's stereo output modes and controls;
`rt64_rice_hash.patch` adds Rice-name matching for converted GLideN64 texture
packs; `rt64_stereo_rect_edges.patch` keeps the per-eye shift of 2D drawing off
framebuffer copies and screen-wide rectangles, which would otherwise leave
stripes of old pixels down the edges of each eye. CMake applies the three in order during configuration, or accepts
an already-patched working tree. The RT64 submodule must be at commit
`844dbff73ce3de83f218e33929819709211448e0`; configuration fails if the patch
cannot be applied or is not already present.

`n64modern_runtime_save_states.patch` adds safe-point snapshots for runtime
threads, timers, VI events, RSP state, and game/patch memory. It applies to
BM64's pinned N64ModernRuntime revision
`0bb76b0fc7078cdec37ec3d220af4aaf8212c611` without changing the submodule pin.
