#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Generate files.wxs ComponentGroup from a staged install tree (heat substitute)."""
import sys
import uuid
from pathlib import Path

stage, out = Path(sys.argv[1]), Path(sys.argv[2])
ns = "http://schemas.microsoft.com/wix/2006/wi"
comps = []
for path in sorted(stage.rglob("*")):
    if not path.is_file():
        continue
    rel = path.relative_to(stage).as_posix()
    cid = "c" + uuid.uuid5(uuid.NAMESPACE_URL, rel).hex[:16]
    comps.append(
        f'    <Component Id="{cid}" Directory="INSTALLDIR" Guid="*">\n'
        f'      <File Id="{cid}f" Source="$(var.StageDir)\\{rel.replace("/", "\\")}" KeyPath="yes" />\n'
        f'    </Component>'
    )
body = "\n".join(comps) or (
    '    <Component Id="Placeholder" Directory="INSTALLDIR" Guid="*">\n'
    '      <CreateFolder />\n'
    '    </Component>'
)
out.write_text(
    '<?xml version="1.0" encoding="utf-8"?>\n'
    f'<Wix xmlns="{ns}">\n'
    '  <Fragment>\n'
    '    <ComponentGroup Id="AppFiles">\n'
    f'{body}\n'
    '    </ComponentGroup>\n'
    '  </Fragment>\n'
    '</Wix>\n',
    encoding='utf-8',
)
