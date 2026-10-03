"""Canonical path identity without allowing links/reparse points to redirect it.

Windows 8.3 names and casing are aliases, not redirects. Inspect every lexical
component *before* resolving aliases: resolve()/samefile() alone follows links.
This is not a sandbox against a process racing writes to the same filesystem.
"""
from pathlib import Path
import stat

from assembler import CompileError


def unredirected(path, *, file=False):
    path = Path(path)
    if '..' in path.parts:
        raise CompileError('Parent traversal is not allowed in source/programmer paths')
    original = path.absolute()
    for part in (*reversed(original.parents), original):
        info = part.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise CompileError('Source/programmer paths must not be redirected by links or reparse points')
    canonical = original.resolve(strict=True)
    if file and not canonical.is_file():
        raise CompileError('Expected a regular source/programmer file')
    return canonical
