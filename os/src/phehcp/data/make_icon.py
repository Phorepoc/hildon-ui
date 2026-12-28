# Copyright The Phorepoc Authors
# SPDX-License-Identifier: BSD-2-Clause
"""make_icon.py CORE -- renders the launcher icon of the Hildon control panel (three sliders) to the Etesian design language
(https://language.etesian-design.com) with core's os/tools/icongen; CORE = a checkout of core. Writes phehcp_icon.svg (the source),
phehcp_icon_tiny.svg (its SVG-Tiny form) and phehcp_icon_preview.png. The registration's phehcp_icon.mif is made from the Tiny form in the
toolchain container: python3 $PHOREPOC_PDK/tools/app_icon_mif.py phehcp_icon_tiny.svg phehcp_icon.mif"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(sys.argv[1], "os", "tools", "icongen"))
import icongen  # noqa: E402
import mbm  # noqa: E402

icongen.GLYPHS["sliders"] = [
    ("line", [(3, 6), (12.5, 6)]), ("circle", 15.5, 6, 2.6), ("line", [(18.5, 6), (21, 6)]),
    ("line", [(3, 12), (5.5, 12)]), ("circle", 8.5, 12, 2.6), ("line", [(11.5, 12), (21, 12)]),
    ("line", [(3, 18), (12.5, 18)]), ("circle", 15.5, 18, 2.6), ("line", [(18.5, 18), (21, 18)])]

if __name__ == "__main__":
    mbm.make_app_icon(HERE, "phehcp", "sliders", icongen.ACCENTS["contacts"], "BSD-2-Clause")
