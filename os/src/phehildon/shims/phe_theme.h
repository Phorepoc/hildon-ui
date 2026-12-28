/* Copyright The Phorepoc Authors */
/* SPDX-License-Identifier: BSD-2-Clause */
/* phe_theme.h -- load the Hildon theme (hildon-theme-alpha, the Maemo Leste default, drawn by the sapwood and pixmap engines): BSD-2-Clause (Phorepoc).
 * The theme's gtkrc is read from wherever its package is installed (phe_res), its pixmap_path is rewritten to the drive-less /resource/gtk/themes/alpha/images, and the engines are named by absolute
 * path (engine "sapwood" -> engine "/resource/gtk/engines/sapwood"; GTK uses an absolute name as it is, GModule maps it to sapwood.dll). GTK path lists are split at the colon, so no path of ours can
 * hold a drive letter: the drive of the theme becomes the current drive instead. Returns TRUE when a theme was found and parsed. Needs phe_respath.h and gtk. */
#ifndef PHE_THEME_H
#define PHE_THEME_H
#include <string.h>
#include <unistd.h>
#include <gtk/gtk.h>
#include "phe_respath.h"

static inline gchar *
phe_theme_replace (gchar *text, const char *from, const char *to)
{
  gchar **parts = g_strsplit (text, from, -1), *out = g_strjoinv (to, parts);
  g_strfreev (parts); g_free (text);
  return out;
}

/* the title bar of a dialog, which on Maemo the window manager paints: the theme's dialog colours and font (gtk-symbian, gdksymbian.h) */
extern void gdk_symbian_set_dialog_frame (gint title_height, void (*draw) (cairo_t *cr, gint width, gint height, const gchar *title));
static void
phe_dialog_title (cairo_t *cr, gint width, gint height, const gchar *title)
{
  GtkStyle *st = gtk_rc_get_style_by_paths (gtk_settings_get_default (), "GtkDialog", "GtkDialog", GTK_TYPE_DIALOG);
  PangoLayout *l = pango_cairo_create_layout (cr); gint th = 0;
  if (!st) st = gtk_widget_get_default_style ();
  gdk_cairo_set_source_color (cr, &st->bg[GTK_STATE_NORMAL]); cairo_paint (cr);
  if (st->font_desc) pango_layout_set_font_description (l, st->font_desc);
  pango_layout_set_text (l, title, -1); pango_layout_set_alignment (l, PANGO_ALIGN_CENTER);
  pango_layout_set_width (l, (width - 32) * PANGO_SCALE); pango_layout_set_ellipsize (l, PANGO_ELLIPSIZE_END);
  pango_layout_get_pixel_size (l, NULL, &th);
  gdk_cairo_set_source_color (cr, &st->fg[GTK_STATE_NORMAL]); cairo_move_to (cr, 16, (height - th) / 2); pango_cairo_show_layout (cr, l);
  g_object_unref (l);
}

static inline gboolean
phe_theme_load (void (*log) (const char *))
{
  const char *rc = phe_res ("resource/gtk/themes/alpha/gtk-2.0/gtkrc"); gchar *text = NULL, *m;
  char root[4];
  gdk_symbian_set_dialog_frame (48, phe_dialog_title);
  if (rc[0] == 'z' && access (rc, F_OK) != 0) return FALSE;
  if (!g_file_get_contents (rc, &text, NULL, NULL)) return FALSE;
  root[0] = rc[0]; root[1] = 58; root[2] = 47; root[3] = 0;
  chdir (root);
  text = phe_theme_replace (text, "/usr/share/themes/alpha/images", "/resource/gtk/themes/alpha/images");
  text = phe_theme_replace (text, "engine \"sapwood\"", "engine \"/resource/gtk/engines/sapwood\"");
  text = phe_theme_replace (text, "engine \"pixmap\"", "engine \"/resource/gtk/engines/pixmap\"");
  gtk_rc_parse_string (text);
  m = g_strdup_printf ("[theme] alpha parsed from %s (%d bytes)", rc, (int) strlen (text)); if (log) log (m); g_free (m);
  g_free (text);
  return TRUE;
}
#endif
