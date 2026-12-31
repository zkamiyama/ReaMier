#!/usr/bin/env python3
"""Archive only the complete tested platform artifacts from the current run."""
from __future__ import annotations
import argparse
import json
import re
from pathlib import Path
import shutil
import zipfile
from dependency_sources import verify_bundle

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for platform, extension in (('linux', 'reaper_reamier.so'), ('windows', 'reaper_reamier.dll')):
        package = args.artifacts / f'ReaMier-{platform}-x64-development'
        required = ['licenses/Slang/LICENSE', 'licenses/Slang/include/slang-cpp-prelude.h',
                    'licenses/LZ4/LICENSE', 'licenses/LZ4/lz4.c', 'licenses/LZ4/lz4.h', 'tools/render_project.lua', 'tools/render_project.py', 'LICENSE', 'README.md', 'THIRD_PARTY_NOTICES.md',
                    f'UserPlugins/{extension}',
                    'UserPlugins/FX/ReaMier.clap', 'UserPlugins/ReaMier/normalize_media.py',
                    'UserPlugins/ReaMier/project_panel.lua', 'UserPlugins/ReaMier/command_log.lua', 'UserPlugins/ReaMier/workspace.lua', 'UserPlugins/ReaMier/ui_theme_tokens.lua', 'UserPlugins/ReaMier/effect_controls.lua', 'UserPlugins/ReaMier/effect_selection.lua', 'UserPlugins/ReaMier/grid_editor.lua',
                    'licenses/REAPER_SDK/LICENSE', 'licenses/CLAP/LICENSE',
                    'licenses/JSON/LICENSE.MIT', 'licenses/WDL/swell.h',
                    'docs/architecture.md', 'docs/testing.md', 'docs/ci-cd.md']
        required += ["UserPlugins/ReaMier/toolbar/ReaMier.ReaperMenu",
                     "UserPlugins/ReaMier/reamier_toolbar" + (".exe" if platform == "windows" else "")]
        menu = Path(__file__).resolve().parents[1] / "assets/ui/toolbar/ReaMier.ReaperMenu"
        required += [f"Data/toolbar_icons/{size}{filename}"
                     for filename in re.findall(r"^icon_\d+=(.+)$", menu.read_text("ascii"), re.M)
                     for size in ("", "150/", "200/")]
        required += ['UserPlugins/ReaMier/video_stack.lua','UserPlugins/ReaMier/ramp_v2.lua','UserPlugins/ReaMier/ramp_editor.lua','UserPlugins/ReaMier/ramp_directions.lua','Effects/ReaMier/video_control_v1.jsfx','UserPlugins/ReaMier/point_effects.lua']
        required += ["UserPlugins/ReaMier/" + module + ".lua" for module in
                     ("motion_layer", "caption_mask", "font_picker", "inline_editor", "inline_settings", "composition_settings", "easing", "easing_graph", "easing_panel")]
        required += ["UserPlugins/ReaMier/effect_ui.lua", "UserPlugins/ReaMier/color_wheel.lua", "UserPlugins/ReaMier/effect_labels.lua", "UserPlugins/ReaMier/tone_curve.lua", "UserPlugins/ReaMier/effect_panel_scale.lua"]
        required += ["UserPlugins/ReaMier/"+f.relative_to(Path(__file__).parent).as_posix()
                     for f in Path(__file__).with_name("effects").glob("*/*.lua")]
        if {p.name for p in (package/"Effects/ReaMier").glob("*.jsfx")} != {
                "video_control_v1.jsfx"}:
            raise SystemExit(f"Unexpected JSFX set in {platform} package")
        if platform == 'windows':
            required += ['docs/release-notes.md', 'DependencySources/README.txt',
                         'UserPlugins/ReaMier/runtime/licenses/mlt-LGPL.txt',
                         'UserPlugins/ReaMier/runtime/licenses/mlt-openfx-GPL.txt',
                         'UserPlugins/ReaMier/runtime/vulkan/reamier_vk_loader.dll',
                         'UserPlugins/ReaMier/runtime/vulkan/Vulkan-Loader.tar.gz',
                         'UserPlugins/ReaMier/runtime/vulkan/Vulkan-Headers.tar.gz',
                         'UserPlugins/ReaMier/runtime/vulkan/revisions.json',
                         'UserPlugins/ReaMier/runtime/lavapipe/reamier_lvp.dll',
                         'UserPlugins/ReaMier/runtime/lavapipe/license.rst',
                         'UserPlugins/ReaMier/runtime/lavapipe/LLVM-LICENSE.txt',
                         'UserPlugins/ReaMier/runtime/dependency-manifest.json',
                         'UserPlugins/ReaMier/runtime/lib/mlt/mltplacebo.dll',
                         'UserPlugins/ReaMier/runtime/licenses/libplacebo-source.tar.gz',
                         'DependencySources/mlt-source.tar.gz', 'DependencySources/vcpkg-source.tar.gz',
                         'DependencySources/mesa-26.3.2.tar.gz', 'DependencySources/source-manifest.json']
        for name in required:
            if not (package / name).is_file() or not (package / name).stat().st_size:
                raise SystemExit(f'Incomplete {platform} package: {name}')
        if platform == 'windows':
            verify_bundle(package / 'DependencySources',
                          package / 'UserPlugins/ReaMier/runtime/dependency-manifest.json')
        archive = shutil.make_archive(str(args.output / f'ReaMier-{platform}-x64'), 'zip', package)
        with zipfile.ZipFile(archive) as bundle:
            damaged = bundle.testzip()
            if damaged is not None:
                raise SystemExit(f'Corrupt {platform} archive: {damaged}')
            for name in required:
                if bundle.getinfo(name).file_size != (package / name).stat().st_size:
                    raise SystemExit(f'Incomplete {platform} archive: {name}')

if __name__ == '__main__':
    main()
