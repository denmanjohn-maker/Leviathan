# Third-party notices

Leviathan is Copyright (C) 2026 Leviathan Audio. It is free software, licensed
under the GNU Affero General Public License, version 3 or (at your option) any
later version. The text is in `LICENSE`.

The Leviathan downloads for macOS (Audio Unit, VST3 plug-in and standalone
app) are built from Leviathan's own code together with the software and the
typeface listed here. Each of those stays under its own terms, given in the
files named below. JUCE is used under version 3 of the GNU Affero General
Public License and the VST 3 SDK under version 3 of the GNU General Public
License, so the downloads as built are covered by version 3 of those licenses.

Leviathan comes with no warranty, to the extent the law allows. See sections
15 and 16 of `LICENSE`.

## Source code

- Leviathan: https://github.com/denmanjohn-maker/Leviathan. Each release is
  built from the tag of the same number.
- JUCE 8.0.4, which carries every other piece of software listed below:
  https://github.com/juce-framework/JUCE at tag `8.0.4`. The build fetches it
  by that tag (see `CMakeLists.txt`).

## What the downloads contain

### JUCE 8.0.4

The framework Leviathan is built on. Copyright (c) Raw Material Software
Limited. Used under the GNU Affero General Public License, version 3: the same
text as `LICENSE`.

### VST 3 SDK (in the VST3 plug-in)

(c) 2024, Steinberg Media Technologies GmbH. The plug-in interfaces are used
under the GNU General Public License, version 3 (`LICENSES/GPL-3.0.txt`), one
of the two licenses Steinberg offers them under. The `base` and `public.sdk`
parts of the SDK are under a BSD-style license (`LICENSES/VST3-SDK-BSD.txt`).

VST® is a registered trademark of Steinberg Media Technologies GmbH.

### AudioUnitSDK (in the Audio Unit)

© 2000-2021 Apple Inc. Apache License, version 2.0: `LICENSES/Apache-2.0.txt`.

### PreSonus Plug-In Extensions (in the VST3 plug-in)

Written and placed in the public domain by PreSonus Software Ltd.

### FLAC 1.4.3 (libFLAC)

Reads FLAC impulse responses. Copyright (C) 2000-2009 Josh Coalson, Copyright
(C) 2011-2023 Xiph.Org Foundation. BSD-style license: `LICENSES/FLAC.txt`.

### Ogg Vorbis (libogg and libvorbis 1.3.7)

Copyright (c) 2002-2020 Xiph.org Foundation. BSD-style license:
`LICENSES/Ogg-Vorbis.txt`.

### zlib 1.2.3

(C) 1995-2004 Jean-loup Gailly and Mark Adler. zlib license:
`LICENSES/zlib.txt`.

### libpng 1.6.37

Copyright (c) 1995-2019 The PNG Reference Library Authors, and the others
named in the license. PNG Reference Library License: `LICENSES/libpng.txt`.

### The Independent JPEG Group's JPEG software, release 6b

This software is based in part on the work of the Independent JPEG Group.
Copyright (C) 1991-1998, Thomas G. Lane. Terms: `LICENSES/IJG-JPEG.txt`.

### HarfBuzz 9.0.0

Text shaping. Copyright of Google, Inc. and the others named in the license.
"Old MIT" license: `LICENSES/HarfBuzz.txt`. One of its files, `hb-ucd.cc`, is
Copyright (C) 2012 Grigori Goronzy and under an ISC-style license:
`LICENSES/HarfBuzz-ucd.txt`.

### SheenBidi

Right-to-left text layout. Copyright (C) 2014-2022 Muhammad Tayyab Akram.
Apache License, version 2.0: `LICENSES/Apache-2.0.txt`.

### Unicode data

JUCE, HarfBuzz and SheenBidi contain tables derived from the Unicode Character
Database and the Unicode emoji data. © Unicode, Inc. Unicode and the Unicode
Logo are registered trademarks of Unicode, Inc. in the U.S. and other
countries. Unicode License: `LICENSES/Unicode.txt`.

### UnifrakturMaguntia (the title typeface)

Copyright (c) 2010, j. 'mach' wust, with Reserved Font Name
UnifrakturMaguntia. Copyright (c) 2009, Peter Wiegel. SIL Open Font License,
version 1.1: `Resources/UnifrakturMaguntia-OFL.txt`. The typeface is included
unchanged and stays under that license; the GNU Affero General Public License
does not apply to it.

## Trademarks

VST is a registered trademark of Steinberg Media Technologies GmbH. Logic Pro,
GarageBand, MainStage, Mac and macOS are trademarks of Apple Inc. Other
product and company names are trademarks of their owners. Naming them says
which hosts and formats Leviathan works with, and does not imply any
affiliation or endorsement.
