# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Leviathan Audio
#
# Checks the license texts kept in this repository against the JUCE checkout the build uses. Run by ctest:
#   cmake -DREPO=<this repository> -DJUCE=<JUCE checkout> -P Tests/CheckNotices.cmake
#
# It fails when JUCE has moved to a version that THIRD-PARTY-NOTICES.md does not name, or whose bundled
# libraries carry different notices. Either way, go through THIRD-PARTY-NOTICES.md and LICENSES/ again.
cmake_minimum_required(VERSION 3.22)

set(problems "")

# A file's text with runs of white space and comment decoration (* / - and the ; CMake splits lists at)
# reduced to single spaces, so that only the words are compared.
function(words out path)
    if(NOT EXISTS "${path}")
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    file(READ "${path}" text)
    string(REGEX REPLACE "[ \t\r\n*/;-]+" " " text " ${text} ")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The text kept here must appear, whole, in the file JUCE ships.
function(kept_in_juce ours theirs)
    words(a "${REPO}/${ours}")
    words(b "${JUCE}/modules/${theirs}")
    string(STRIP "${a}" a)
    string(FIND "${b}" "${a}" at)
    if(a STREQUAL "" OR at EQUAL -1)
        set(problems "${problems}\n  ${ours} is not what JUCE ships in modules/${theirs}" PARENT_SCOPE)
    endif()
endfunction()

kept_in_juce(LICENSES/Apache-2.0.txt   "juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt")
kept_in_juce(LICENSES/Apache-2.0.txt   "juce_graphics/unicode/sheenbidi/LICENSE")
kept_in_juce(LICENSES/VST3-SDK-BSD.txt "juce_audio_processors/format_types/VST3_SDK/base/LICENSE.txt")
kept_in_juce(LICENSES/VST3-SDK-BSD.txt "juce_audio_processors/format_types/VST3_SDK/public.sdk/LICENSE.txt")
kept_in_juce(LICENSES/FLAC.txt         "juce_audio_formats/codecs/flac/Flac Licence.txt")
kept_in_juce(LICENSES/Ogg-Vorbis.txt   "juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt")
kept_in_juce(LICENSES/zlib.txt         "juce_core/zip/zlib/README")
kept_in_juce(LICENSES/libpng.txt       "juce_graphics/image_formats/pnglib/LICENSE")
kept_in_juce(LICENSES/IJG-JPEG.txt     "juce_graphics/image_formats/jpglib/README")
kept_in_juce(LICENSES/HarfBuzz.txt     "juce_graphics/fonts/harfbuzz/COPYING")
kept_in_juce(LICENSES/HarfBuzz-ucd.txt "juce_graphics/fonts/harfbuzz/hb-ucd.cc")

# The VST 3 interfaces must still be offered under the GPL, version 3, which is how they are used here.
words(vst3 "${JUCE}/modules/juce_audio_processors/format_types/VST3_SDK/pluginterfaces/LICENSE.txt")
string(FIND "${vst3}" "General Public License (GPL) Version 3" at)
if(at EQUAL -1)
    set(problems "${problems}\n  the VST 3 SDK in JUCE no longer names the GPL, version 3, as one of its licenses")
endif()

# The notices name the JUCE version they were written against.
file(STRINGS "${JUCE}/CMakeLists.txt" line REGEX "^project\\(JUCE VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" version "${line}")
file(READ "${REPO}/THIRD-PARTY-NOTICES.md" notices)
string(FIND "${notices}" "JUCE ${version}" at)
if(version STREQUAL "" OR at EQUAL -1)
    set(problems "${problems}\n  THIRD-PARTY-NOTICES.md does not name JUCE ${version}, the version being built")
endif()

# The installer shows the license with each paragraph on one line: the same words as LICENSE.
words(license "${REPO}/LICENSE")
words(installer "${REPO}/Installer/resources/LICENSE.txt")
if(license STREQUAL "" OR NOT license STREQUAL installer)
    set(problems "${problems}\n  Installer/resources/LICENSE.txt does not have the same words as LICENSE")
endif()

if(NOT problems STREQUAL "")
    message(FATAL_ERROR "License notices need another look:${problems}")
endif()
message(STATUS "License notices match JUCE ${version}")
