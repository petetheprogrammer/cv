"""Build-time only: compile original receivers into native executable data.

No source, includes, assembly listing, or standalone bytecode is installed.
This is source-free distribution, not encryption or standalone subscription DRM.
"""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / 'titan'))
from compiler import compile_file

CONTROLLERS = (
    ('aim', 'apollo_aim_engine.gpc'),
    ('green-meter', 'apollo_green_meter.gpc'),
    ('fishing', 'apollo_fishing.gpc'),
    ('auto-swing', 'apollo_auto_swing.gpc'),
    ('pinpoint', 'apollo_pinpoint.gpc'),
    ('assisted-pitch', 'apollo_assisted_pitch.gpc'),
)


def render(root):
    records = []
    for identity, source in CONTROLLERS:
        image, _, _ = compile_file(root / 'gpc' / source)
        records.append('    {' + json.dumps(identity) + ', "' + image.hex() + '"},')
    return ('// Generated from private build inputs; contains bytecode only.\n'
            'static constexpr struct { const char* id; const char* hex; } controllerImages[] = {\n'
            + '\n'.join(records) + '\n};\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    content = render(args.root.resolve())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if not args.output.exists() or args.output.read_text(encoding='utf-8') != content:
        args.output.write_text(content, encoding='utf-8')
