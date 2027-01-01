# SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

project = "Kaira"
author = 'Muhammet Taha "terra2o" Kırçalı'
copyright = '2026, Muhammet Taha "terra2o" Kırçalı'
release = "0.105.0"

extensions = [
    "myst_parser",
]

source_suffix = {
    ".md": "markdown",
}

root_doc = "index"

html_theme = "sphinx_rtd_theme"
html_title = f"{project} {release} Manual"

exclude_patterns = [
    "_build",
    "Thumbs.db",
    ".DS_Store",
]
