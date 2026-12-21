#!/usr/bin/env python3
"""Archive only the complete tested platform artifacts from the current run."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import shutil
import zipfile
from distribution_sources import SOURCE_GUIDE, source_asset, verify_split

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--commit', required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    from generate_point_effects import catalog_records
    points = catalog_records(Path(__file__).resolve().parents[1])
    for platform, extension in (('linux', 'reaper_reamier.so'), ('windows', 'reaper_reamier.dll')):
        package = args.artifacts / f'ReaMier-{platform}-x64-development'
        required = ['licenses/Slang/LICENSE', 'licenses/LZ4/LICENSE', SOURCE_GUIDE,
                    'tools/render_project.lua', 'tools/render_project.py', 'LICENSE', 'README.md', 'THIRD_PARTY_NOTICES.md',
                    f'UserPlugins/{extension}', 'Effects/ReaMier/opacity_v1.jsfx', 'Effects/ReaMier/time_remap_v1.jsfx',
                    'Effects/ReaMier/brightness_v1.jsfx', 'Effects/ReaMier/transform_v1.jsfx',
                    'UserPlugins/FX/ReaMier.clap', 'UserPlugins/ReaMier/normalize_media.py',
                    'UserPlugins/ReaMier/project_panel.lua', 'UserPlugins/ReaMier/effect_controls.lua', 'UserPlugins/ReaMier/grid_editor.lua',
                    'licenses/REAPER_SDK/LICENSE', 'licenses/CLAP/LICENSE',
                    'licenses/JSON/LICENSE.MIT',
                    'docs/architecture.md', 'docs/testing.md', 'docs/ci-cd.md']
        required += ['UserPlugins/ReaMier/video_stack.lua','Effects/ReaMier/video_control_v1.jsfx','UserPlugins/ReaMier/point_effects.lua']
        required += ["UserPlugins/ReaMier/effect_ui.lua", "UserPlugins/ReaMier/color_wheel.lua"]
        required += ["UserPlugins/ReaMier/"+f.relative_to(Path(__file__).parent).as_posix()
                     for f in Path(__file__).with_name("effects").glob("*/*.lua")]
        required += [f"Effects/ReaMier/{effect['key']}_v1.jsfx" for effect in points]
        if platform == 'windows':
            required += ['UserPlugins/ReaMier/runtime/vulkan/reamier_vk_loader.dll',
                         'UserPlugins/ReaMier/runtime/vulkan/revisions.json',
                         'UserPlugins/ReaMier/runtime/lavapipe/reamier_lvp.dll',
                         'UserPlugins/ReaMier/runtime/lavapipe/license.rst',
                         'UserPlugins/ReaMier/runtime/lavapipe/LLVM-LICENSE.txt',
                         'UserPlugins/ReaMier/runtime/dependency-manifest.json',
                         'UserPlugins/ReaMier/runtime/lib/mlt/mltplacebo.dll']
        for name in required:
            if not (package / name).is_file() or not (package / name).stat().st_size:
                raise SystemExit(f'Incomplete {platform} package: {name}')
        source = args.artifacts / f'ReaMier-{platform}-x64-dependency-sources' / source_asset(platform)
        try:
            entries = verify_split(package, source, platform, args.tag, args.commit)
        except (OSError, ValueError) as error:
            raise SystemExit(f'Incomplete {platform} corresponding sources: {error}') from error
        shutil.copyfile(source, args.output / source.name)
        print(f'{platform}: verified {entries} source/provenance entries in {source.name}')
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
