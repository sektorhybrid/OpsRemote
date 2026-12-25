# Icon themes

Subsets of freedesktop icon themes: only the icons Portable Terminal uses (actions, folders, and SFTP file types). Files are copied unmodified from the pinned upstream releases below, after checking that each is a plain, single SVG drawing. Refresh them with `scripts/internal/update-icon-themes.py`.

| Theme | Release | Icons | License | Source |
|---|---|---|---|---|
| Breeze | v6.31.0 | 112 | LGPL-3.0-or-later | https://codeload.github.com/KDE/breeze-icons/tar.gz/refs/tags/v6.31.0 |
| Papirus | 20260801 | 120 | GPL-3.0-only | https://codeload.github.com/PapirusDevelopmentTeam/papirus-icon-theme/tar.gz/refs/tags/20260801 |
| Papirus Dark | 20260801 | 120 | GPL-3.0-only | https://codeload.github.com/PapirusDevelopmentTeam/papirus-icon-theme/tar.gz/refs/tags/20260801 |
| Adwaita | 51.0 | 46 | LGPL-3.0 (dual-licensed with CC-BY-SA-3.0; used under LGPL-3.0) | https://gitlab.gnome.org/GNOME/adwaita-icon-theme/-/archive/51.0/adwaita-icon-theme-51.0.tar.gz |
| Yaru | r29 | 35 | CC-BY-SA-4.0 / GPL-3.0 | https://codeload.github.com/ubuntu/yaru/tar.gz/refs/tags/r29 |
| Tela | 2026-07-07 | 77 | GPL-3.0-only | https://codeload.github.com/vinceliuice/Tela-icon-theme/tar.gz/refs/tags/2026-07-07 |
| Fluent | 2026-07-27 | 93 | GPL-3.0-only | https://codeload.github.com/vinceliuice/Fluent-icon-theme/tar.gz/refs/tags/2026-07-27 |
| Colloid | 2026-08-10 | 81 | GPL-3.0-only | https://codeload.github.com/vinceliuice/Colloid-icon-theme/tar.gz/refs/tags/2026-08-10 |
| Qogir | 2025-02-15 | 93 | GPL-3.0-only | https://codeload.github.com/vinceliuice/Qogir-icon-theme/tar.gz/refs/tags/2025-02-15 |
| WhiteSur | 2026-09-10 | 97 | GPL-3.0-only | https://codeload.github.com/vinceliuice/WhiteSur-icon-theme/tar.gz/refs/tags/2026-09-10 |
| elementary | 9.0.0 | 66 | GPL-3.0-only | https://codeload.github.com/elementary/icons/tar.gz/refs/tags/9.0.0 |
| Papirus Orange | (from Papirus) | | as Papirus | Papirus, recoloured by `update-icon-themes.py` |
| WhiteSur Dark Orange | (from WhiteSur-Dark) | | as WhiteSur-Dark | WhiteSur-Dark, recoloured by `update-icon-themes.py` |
| WhiteSur Orange | (from WhiteSur) | | as WhiteSur | WhiteSur, recoloured by `update-icon-themes.py` |
| WhiteSur Dark | (from WhiteSur) | | as WhiteSur | WhiteSur's dark variant, made as its installer makes it, by `update-icon-themes.py` |
| Papirus Readable | (from Papirus) | | as Papirus | Papirus, its dark one-colour icons in a middle grey and its folder with a paler front, by `update-icon-themes.py` |
| Papirus Orange Readable | (from Papirus-Orange) | | as Papirus-Orange | Papirus-Orange, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| Fluent Readable | (from Fluent) | | as Fluent | Fluent, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| WhiteSur Readable | (from WhiteSur) | | as WhiteSur | WhiteSur, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| WhiteSur Orange Readable | (from WhiteSur-Orange) | | as WhiteSur-Orange | WhiteSur-Orange, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| Adwaita Readable | (from Adwaita) | | as Adwaita | Adwaita, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| Breeze Readable | (from Breeze) | | as Breeze | Breeze, its dark one-colour icons in a middle grey and its folder with a paler front, by `update-icon-themes.py` |
| Colloid Readable | (from Colloid) | | as Colloid | Colloid, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |
| Tela Readable | (from Tela) | | as Tela | Tela, its dark one-colour icons in a middle grey, by `update-icon-themes.py` |

Each theme's folder contains its upstream license files. Icons a theme does not provide fall back to the application's built-in icons. Recoloured themes are modified copies: their coloured parts take a pale, matte tint (see `TINTED` in the script). Readable themes too: one middle grey that shows on light and dark windows (see `READABLE`).
