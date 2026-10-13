"""Install the reviewed Windows Qt kit with aqt's checksum verification intact.

aqt 3.3.0 does not map win64_mingw to Qt 6.11's split `*_mingw`
repository. Adapt only that directory lookup; all metadata/archive downloads,
hash verification, extraction and Qt relocation remain aqt's responsibility.
"""
import argparse
from importlib.metadata import version
from pathlib import Path
import sys

QT_VERSION = '6.11.3'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1] / '.deps/Qt')
    args = parser.parse_args()
    if version('aqtinstall') != '3.3.0':
        raise RuntimeError('Review the Qt repository adapter before changing aqtinstall.')
    from aqt import main as install
    from aqt.archives import QtArchives
    original = QtArchives._arch_ext

    def repository_suffix(self):
        if (self.os_name, self.target, str(self.version), self.arch) == (
                'windows', 'desktop', QT_VERSION, 'win64_mingw'):
            return '_mingw'
        return original(self)

    QtArchives._arch_ext = repository_suffix
    sys.argv = ['aqt', 'install-qt', 'windows', 'desktop', QT_VERSION, 'win64_mingw',
                '--archives', 'qtbase', '--modules', 'qtnetworkauth', '-O', str(args.output)]
    try:
        return install()
    finally:
        QtArchives._arch_ext = original


if __name__ == '__main__':
    sys.exit(main())
