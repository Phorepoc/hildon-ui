# Copyright The Phorepoc Authors
# SPDX-License-Identifier: BSD-2-Clause
# sapwood_patch.py DIR -- the patches of build_sapwood_x32.sh to the upstream engine sources copied into DIR: no X-pixmap masks (shaped windows and 1-bit masks are not supported), so
# the mask the renderer would create is NULL, and the shape code of sapwood-style.c is off.
import sys

d = sys.argv[1]
p = d + '/theme-pixbuf.c'
s = open(p).read()
s = s.replace('mask = gdk_pixmap_new (NULL, mask_width, mask_height, 1);', 'mask = NULL;')
s = s.replace('mask = gdk_pixmap_new (NULL, pixbuf_width, pixbuf_height, 1);', 'mask = NULL;')
s = s.replace('g_object_unref (mask);', 'if (mask) g_object_unref (mask);')
s = s.replace('if (gdk_error_trap_pop ())', 'if (0)')
if 'sapwood-pixmap.h' not in s:
    s = s.replace('#include "theme-pixbuf.h"', '#include "theme-pixbuf.h"\n#include "sapwood-pixmap.h"', 1)
# realpath () asks the file system for every part of the path, about 25 ms for an image on Symbian, and a theme names hundreds of images in one directory:
# the directory's real path is kept (a symbolic link among the images themselves does not exist there)
if 'phe_realpath' not in s:
    s = s.replace('void\ntheme_pixbuf_set_filename (ThemePixbuf *theme_pb,', '''static char *
phe_realpath (const char *filename, char *abspath)
{
  static char *asked, *real;
  char *dir = g_path_get_dirname (filename), *base = g_path_get_basename (filename);
  gboolean ok = TRUE;

  if (!asked || strcmp (asked, dir) != 0)
    {
      ok = realpath (dir, abspath) != NULL;
      if (ok)
        {
          g_free (asked);
          g_free (real);
          asked = g_strdup (dir);
          real = g_strdup (abspath);
        }
    }
  if (ok)
    g_snprintf (abspath, PATH_MAX + 1, "%s%s%s", real, g_str_has_suffix (real, "/") ? "" : "/", base);
  g_free (dir);
  g_free (base);
  return ok ? abspath : NULL;
}

void
theme_pixbuf_set_filename (ThemePixbuf *theme_pb,''', 1).replace('if (realpath (filename, abspath))', 'if (phe_realpath (filename, abspath))')
    assert s.count('phe_realpath (') == 2
open(p, 'w').write(s)
p = d + '/sapwood-style.c'
s = open(p).read()
s = s.replace('if (image->background_shaped &&', 'if (0 && image->background_shaped &&')
open(p, 'w').write(s)
print('sapwood patched')
