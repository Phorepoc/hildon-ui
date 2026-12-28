/* Copyright The Phorepoc Authors */
/* SPDX-License-Identifier: BSD-2-Clause */
/* phe_hcp_itemwidth.h -- included (-include) into hcp-app-view.c: its item width is the N900's (480 - 3 margins = 432 px in
   portrait), wider than a 360 px screen, so the grid overflowed and the pannable area scrolled it sideways on a tap.
   phe_hcp_set_item_width (phehcp_osso.c) keeps the width inside the screen.
   hcp_app_view_populate loads all icons of a category and lays its grid out, and then does it again for every grid when it sets the number of
   columns. The first time is for nothing: phe_hcp_refresh_icons leaves a grid alone that has no item width yet. */
#ifndef PHE_HCP_ITEMWIDTH_H
#define PHE_HCP_ITEMWIDTH_H
struct _GtkIconView;
void phe_hcp_set_item_width (struct _GtkIconView *view, int width);
#define gtk_icon_view_set_item_width phe_hcp_set_item_width
#include "hcp-grid.h"
void phe_hcp_refresh_icons (HCPGrid *grid);
#define hcp_grid_refresh_icons phe_hcp_refresh_icons
#endif
